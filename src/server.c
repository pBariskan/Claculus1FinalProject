/**
 * @file server.c
 * @brief Chat server: accepts connections and runs one thread per client.
 *
 * Usage: chat_server [port]
 *
 * The main thread only waits in accept(). Each accepted client gets its
 * own handler thread that reads lines, parses them with protocol_parse()
 * and answers. Shared state (who is online) lives in a ClientList, whose
 * mutex keeps the handler threads from corrupting it.
 */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "client_list.h"
#include "config.h"
#include "log.h"
#include "net.h"
#include "protocol.h"

/** Everything a handler thread needs, owned by that thread. */
typedef struct {
    ClientList *clients;
    int id;
    int fd;
} Session;

static const char *const HELP_LINES[] = {
    "* Commands:",
    "*   <text>              message everyone",
    "*   /nick <name>        change your name",
    "*   /msg <name> <text>  private message",
    "*   /list               who is online",
    "*   /help               this help",
    "*   /quit               leave",
};

/* Send a line to this session only. Failures surface on the next read. */
static void reply(const Session *s, const char *line)
{
    (void)net_send_line(s->fd, line);
}

static void handle_say(const Session *s, const char *me, const Command *cmd)
{
    char out[CHAT_OUT_MAX];
    snprintf(out, sizeof out, "[%s] %s", me, cmd->text);
    cl_broadcast(s->clients, s->id, out);
}

static void handle_nick(const Session *s, const char *me, const Command *cmd)
{
    char out[CHAT_OUT_MAX];
    switch (cl_rename(s->clients, s->id, cmd->target)) {
    case CL_OK:
        snprintf(out, sizeof out, "* %s is now known as %s", me, cmd->target);
        cl_broadcast(s->clients, -1, out);
        LOG_INFO("%s renamed to %s", me, cmd->target);
        break;
    case CL_NAME_TAKEN:
        snprintf(out, sizeof out, "! The name %s is taken", cmd->target);
        reply(s, out);
        break;
    case CL_INVALID:
        reply(s, "! Invalid name");
        break;
    }
}

static void handle_msg(const Session *s, const char *me, const Command *cmd)
{
    char out[CHAT_OUT_MAX];
    snprintf(out, sizeof out, "[PM from %s] %s", me, cmd->text);
    if (cl_send_to_name(s->clients, cmd->target, out)) {
        snprintf(out, sizeof out, "[PM to %s] %s", cmd->target, cmd->text);
    } else {
        snprintf(out, sizeof out, "! No user named %s", cmd->target);
    }
    reply(s, out);
}

static void handle_list(const Session *s)
{
    char names[CHAT_OUT_MAX - 16];
    char out[CHAT_OUT_MAX];
    cl_names(s->clients, names, sizeof names);
    snprintf(out, sizeof out, "* Online (%zu): %s", cl_count(s->clients), names);
    reply(s, out);
}

/**
 * Act on one parsed command.
 * @return false when the client asked to leave.
 */
static bool dispatch(const Session *s, const Command *cmd)
{
    char me[CHAT_NAME_MAX + 1];
    if (!cl_get_name(s->clients, s->id, me, sizeof me)) {
        return false; /* slot vanished: cannot happen while we own it */
    }

    switch (cmd->type) {
    case CMD_SAY:
        handle_say(s, me, cmd);
        break;
    case CMD_NICK:
        handle_nick(s, me, cmd);
        break;
    case CMD_MSG:
        handle_msg(s, me, cmd);
        break;
    case CMD_LIST:
        handle_list(s);
        break;
    case CMD_HELP:
        for (size_t i = 0; i < sizeof HELP_LINES / sizeof HELP_LINES[0]; i++) {
            reply(s, HELP_LINES[i]);
        }
        break;
    case CMD_QUIT:
        reply(s, "* Bye!");
        return false;
    }
    return true;
}

static void *client_thread(void *arg)
{
    Session session = *(Session *)arg;
    free(arg);

    char name[CHAT_NAME_MAX + 1] = "?";
    char out[CHAT_OUT_MAX];
    cl_get_name(session.clients, session.id, name, sizeof name);

    snprintf(out, sizeof out, "* Welcome, %s! Type /help for commands.", name);
    reply(&session, out);
    snprintf(out, sizeof out, "* %s joined", name);
    cl_broadcast(session.clients, session.id, out);
    LOG_INFO("%s connected (slot %d)", name, session.id);

    LineReader reader;
    lr_init(&reader);
    char line[CHAT_LINE_MAX + 1];
    bool running = true;

    while (running) {
        LrStatus status = lr_read_line(&reader, session.fd, line, sizeof line);
        if (status == LR_EOF || status == LR_ERROR) {
            break;
        }
        if (status == LR_TOO_LONG) {
            reply(&session, "! Message too long");
            continue;
        }

        Command cmd;
        ParseStatus parsed = protocol_parse(line, &cmd);
        if (parsed == PARSE_EMPTY) {
            continue;
        }
        if (parsed != PARSE_OK) {
            snprintf(out, sizeof out, "! %s", protocol_status_str(parsed));
            reply(&session, out);
            continue;
        }
        running = dispatch(&session, &cmd);
    }

    /* Read the current name: the user may have renamed since joining. */
    cl_get_name(session.clients, session.id, name, sizeof name);
    cl_remove(session.clients, session.id);
    close(session.fd);
    snprintf(out, sizeof out, "* %s left", name);
    cl_broadcast(session.clients, -1, out);
    LOG_INFO("%s disconnected", name);
    return NULL;
}

/* Hand a freshly accepted socket to a new detached thread. */
static void start_session(ClientList *clients, int fd)
{
    int id = cl_add(clients, fd);
    if (id < 0) {
        LOG_WARN("server full, refusing connection");
        (void)net_send_line(fd, "! Server is full, try again later");
        close(fd);
        return;
    }

    Session *session = malloc(sizeof *session);
    if (session == NULL) {
        LOG_ERROR("out of memory");
        cl_remove(clients, id);
        close(fd);
        return;
    }
    session->clients = clients;
    session->id = id;
    session->fd = fd;

    pthread_t thread;
    int rc = pthread_create(&thread, NULL, client_thread, session);
    if (rc != 0) {
        LOG_ERROR("pthread_create: %s", strerror(rc));
        free(session);
        cl_remove(clients, id);
        close(fd);
        return;
    }
    pthread_detach(thread); /* nobody joins it; it cleans up after itself */
}

int main(int argc, char **argv)
{
    uint16_t port = CHAT_DEFAULT_PORT;
    if (argc > 2 || (argc == 2 && !net_parse_port(argv[1], &port))) {
        fprintf(stderr, "usage: %s [port]   (port 1-65535, default %d)\n",
                argv[0], CHAT_DEFAULT_PORT);
        return EXIT_FAILURE;
    }

    /* Writing to a socket the peer already closed raises SIGPIPE, which
     * would kill the whole server. Ignore it and handle the error code. */
    signal(SIGPIPE, SIG_IGN);

    int listen_fd = net_listen(port);
    if (listen_fd < 0) {
        return EXIT_FAILURE;
    }

    ClientList clients;
    cl_init(&clients);
    LOG_INFO("listening on port %u (max %d clients)", (unsigned)port, CHAT_MAX_CLIENTS);

    for (;;) {
        int fd = accept(listen_fd, NULL, NULL);
        if (fd < 0) {
            if (errno != EINTR) {
                LOG_WARN("accept: %s", strerror(errno));
            }
            continue;
        }
        start_session(&clients, fd);
    }
}
