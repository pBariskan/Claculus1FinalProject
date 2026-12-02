/*
 * server.c - The chat server.
 *
 * Usage: chat_server [port]
 *
 * HOW SEVERAL USERS ARE SERVED AT THE SAME TIME (threads):
 *
 *   main thread         waits for new connections (accept) and, for each
 *                       one, starts a new thread running handle_client().
 *   handle_client()     one per user, all running in parallel. Each one
 *                       waits for its own user's lines, checks them with
 *                       parse_command() and acts on them.
 *
 * So while one thread is busy receiving a file from alice, other threads
 * keep serving bob and carol. The only thing the threads share is the
 * ClientList, which protects itself with a mutex (see client_list.h).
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

/* Everything one handle_client() thread needs to know. */
typedef struct {
    ClientList *client_list; /* shared by all threads        */
    int id;                  /* this user's slot in the list */
    int socket;              /* connection to this user      */
    LineReader reader;       /* collects this user's lines   */
} Session;

static const char *const HELP_TEXT[] = {
    "* Commands:",
    "*   <text>              message everyone",
    "*   /nick <name>        change your name",
    "*   /msg <name> <text>  private message",
    "*   /send <name> <file> send a file",
    "*   /list               who is online",
    "*   /help               this help",
    "*   /quit               leave",
};

/* Send a line to this session's user only. */
static void reply(Session *session, const char *line)
{
    send_line(session->socket, line);
}

/* ---------------------------------------------------------------------
 * One function per command. "my_name" is the sender's current name.
 * ------------------------------------------------------------------ */

static void handle_say(Session *session, const char *my_name, const Command *command)
{
    char line[MAX_OUTPUT_LENGTH];
    snprintf(line, sizeof line, "[%s] %s", my_name, command->text);
    client_list_send_to_all(session->client_list, session->id, line);
}

static void handle_nick(Session *session, const char *my_name, const Command *command)
{
    char line[MAX_OUTPUT_LENGTH];
    switch (client_list_rename(session->client_list, session->id, command->target_name)) {
    case RENAME_OK:
        snprintf(line, sizeof line, "* %s is now known as %s", my_name, command->target_name);
        client_list_send_to_all(session->client_list, -1, line);
        LOG_INFO("%s renamed to %s", my_name, command->target_name);
        break;
    case RENAME_NAME_TAKEN:
        snprintf(line, sizeof line, "! The name %s is taken", command->target_name);
        reply(session, line);
        break;
    case RENAME_INVALID:
        reply(session, "! Invalid name");
        break;
    }
}

static void handle_msg(Session *session, const char *my_name, const Command *command)
{
    char line[MAX_OUTPUT_LENGTH];
    snprintf(line, sizeof line, "[PM from %s] %s", my_name, command->text);

    if (client_list_send_to_one(session->client_list, command->target_name, line)) {
        snprintf(line, sizeof line, "[PM to %s] %s", command->target_name, command->text);
    } else {
        snprintf(line, sizeof line, "! No user named %s", command->target_name);
    }
    reply(session, line);
}

static void handle_list(Session *session)
{
    char names[MAX_OUTPUT_LENGTH - 32];
    char line[MAX_OUTPUT_LENGTH];
    client_list_all_names(session->client_list, names, sizeof names);
    snprintf(line, sizeof line, "* Online (%zu): %s",
             client_list_count(session->client_list), names);
    reply(session, line);
}

/* The "/file" line has arrived; the file's bytes come right after it.
 * Returns false if the connection broke while receiving. */
static bool handle_file(Session *session, const char *my_name, const Command *command)
{
    /* Room for the whole file. +1 so that malloc never gets 0 for an
     * empty file (malloc(0) may return NULL). */
    char *data = malloc(command->file_size + 1);
    if (data == NULL) {
        LOG_ERROR("out of memory for a %zu byte file", command->file_size);
        return false; /* we cannot skip the bytes, so end the connection */
    }

    /* Always read the bytes first, even if the receiver does not exist:
     * otherwise they would be mistaken for chat lines afterwards. */
    if (read_bytes(&session->reader, session->socket, data, command->file_size) != READ_OK) {
        free(data);
        return false;
    }

    char line[MAX_OUTPUT_LENGTH];
    if (client_list_send_file(session->client_list, command->target_name, my_name,
                              command->filename, data, command->file_size)) {
        snprintf(line, sizeof line, "* Sent %s (%zu bytes) to %s",
                 command->filename, command->file_size, command->target_name);
        LOG_INFO("%s sent %s (%zu bytes) to %s", my_name, command->filename,
                 command->file_size, command->target_name);
    } else {
        snprintf(line, sizeof line, "! No user named %s", command->target_name);
    }
    reply(session, line);
    free(data);
    return true;
}

/* Run one command. Returns false when the connection should end. */
static bool run_command(Session *session, const Command *command)
{
    char my_name[MAX_NAME_LENGTH + 1];
    client_list_get_name(session->client_list, session->id, my_name, sizeof my_name);

    switch (command->type) {
    case CMD_SAY:
        handle_say(session, my_name, command);
        return true;
    case CMD_NICK:
        handle_nick(session, my_name, command);
        return true;
    case CMD_MSG:
        handle_msg(session, my_name, command);
        return true;
    case CMD_LIST:
        handle_list(session);
        return true;
    case CMD_HELP:
        for (size_t i = 0; i < sizeof HELP_TEXT / sizeof HELP_TEXT[0]; i++) {
            reply(session, HELP_TEXT[i]);
        }
        return true;
    case CMD_FILE:
        return handle_file(session, my_name, command);
    case CMD_QUIT:
        reply(session, "* Bye!");
        return false;
    }
    return true;
}

/* ---------------------------------------------------------------------
 * The thread that serves one user from connect to disconnect
 * ------------------------------------------------------------------ */

static void *handle_client(void *argument)
{
    Session *session = argument;
    char name[MAX_NAME_LENGTH + 1];
    char line[MAX_OUTPUT_LENGTH];

    client_list_get_name(session->client_list, session->id, name, sizeof name);
    snprintf(line, sizeof line, "* Welcome, %s! Type /help for commands.", name);
    reply(session, line);
    snprintf(line, sizeof line, "* %s joined", name);
    client_list_send_to_all(session->client_list, session->id, line);
    LOG_INFO("%s connected", name);

    /* Read and handle lines until the user quits or disconnects. */
    char input[MAX_LINE_LENGTH + 1];
    bool keep_going = true;
    while (keep_going) {
        ReadResult read_result = read_line(&session->reader, session->socket, input);
        if (read_result == READ_CLOSED || read_result == READ_ERROR) {
            break;
        }
        if (read_result == READ_TOO_LONG) {
            reply(session, "! Message too long");
            continue;
        }

        Command command;
        ParseResult parse_result = parse_command(input, &command);
        if (parse_result == PARSE_OK) {
            keep_going = run_command(session, &command);
        } else if (strncmp(input, "/file ", 6) == 0) {
            /* A bad /file header: we do not know how many file bytes
             * follow, so we cannot tell where the next line starts.
             * The only safe choice is to end the connection. */
            snprintf(line, sizeof line, "! %s", parse_error_message(parse_result));
            reply(session, line);
            keep_going = false;
        } else if (parse_result != PARSE_EMPTY_LINE) {
            snprintf(line, sizeof line, "! %s", parse_error_message(parse_result));
            reply(session, line);
        }
    }

    /* Clean up. Read the name again: the user may have renamed. */
    client_list_get_name(session->client_list, session->id, name, sizeof name);
    client_list_remove(session->client_list, session->id);
    close(session->socket);
    snprintf(line, sizeof line, "* %s left", name);
    client_list_send_to_all(session->client_list, -1, line);
    LOG_INFO("%s disconnected", name);

    free(session); /* allocated by start_client_thread() */
    return NULL;
}

/* Register a new connection and start a thread for it. */
static void start_client_thread(ClientList *client_list, int client_socket)
{
    int id = client_list_add(client_list, client_socket);
    if (id == -1) {
        LOG_WARNING("server full, refusing a connection");
        send_line(client_socket, "! Server is full, try again later");
        close(client_socket);
        return;
    }

    /* The Session must live as long as the thread does, so it goes on the
     * heap (malloc), not on this function's stack. The thread frees it. */
    Session *session = malloc(sizeof *session);
    if (session == NULL) {
        LOG_ERROR("out of memory");
        client_list_remove(client_list, id);
        close(client_socket);
        return;
    }
    session->client_list = client_list;
    session->id = id;
    session->socket = client_socket;
    line_reader_init(&session->reader);

    pthread_t thread;
    int error = pthread_create(&thread, NULL, handle_client, session);
    if (error != 0) {
        LOG_ERROR("cannot start thread: %s", strerror(error));
        free(session);
        client_list_remove(client_list, id);
        close(client_socket);
        return;
    }
    /* Detached: the thread cleans up by itself when it ends, and nobody
     * has to wait for it with pthread_join(). */
    pthread_detach(thread);
}

int main(int argc, char **argv)
{
    uint16_t port = DEFAULT_PORT;
    if (argc > 2 || (argc == 2 && !parse_port(argv[1], &port))) {
        fprintf(stderr, "usage: %s [port]   (1-65535, default %d)\n", argv[0], DEFAULT_PORT);
        return EXIT_FAILURE;
    }

    /* Sending to a user who just disconnected raises the signal SIGPIPE,
     * which would kill the whole server. Ignoring it makes send() return
     * an error instead, which we already handle. */
    signal(SIGPIPE, SIG_IGN);

    int server_socket = create_server_socket(port);
    if (server_socket < 0) {
        return EXIT_FAILURE;
    }

    ClientList client_list;
    client_list_init(&client_list);
    LOG_INFO("listening on port %u (max %d users)", (unsigned)port, MAX_CLIENTS);

    /* 4. accept(): wait for the next user, then hand them to a thread. */
    for (;;) {
        int client_socket = accept(server_socket, NULL, NULL);
        if (client_socket < 0) {
            if (errno != EINTR) {
                LOG_WARNING("accept: %s", strerror(errno));
            }
            continue;
        }
        start_client_thread(&client_list, client_socket);
    }
}
