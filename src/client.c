/**
 * @file client.c
 * @brief Terminal chat client.
 *
 * Usage: chat_client [host] [port] [nickname]
 *
 * Two threads, because two things can happen at any moment:
 *   - main thread:     waits for the user to type, sends each line;
 *   - receiver thread: waits for the server, prints each line.
 * With a single thread, a message from someone else could only appear
 * after you pressed Enter.
 */
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "config.h"
#include "log.h"
#include "net.h"
#include "protocol.h"

/* Set by the main thread before it sends /quit, so the receiver knows
 * the coming disconnect is expected. */
static atomic_bool g_quitting = false;

static void *receiver_thread(void *arg)
{
    int fd = *(int *)arg;
    LineReader reader;
    lr_init(&reader);
    char line[CHAT_LINE_MAX + 1];

    for (;;) {
        LrStatus status = lr_read_line(&reader, fd, line, sizeof line);
        if (status == LR_LINE) {
            printf("%s\n", line);
            fflush(stdout);
        } else if (status == LR_EOF || status == LR_ERROR) {
            break;
        }
        /* LR_TOO_LONG: the server never sends those; skip quietly. */
    }

    if (!atomic_load(&g_quitting)) {
        /* The server went away while the user may be typing: the main
         * thread is stuck in fgets(), so end the program from here. */
        printf("* Disconnected from server\n");
        exit(EXIT_SUCCESS);
    }
    return NULL;
}

/* Strip the newline fgets leaves; false if the line did not fit. */
static bool chomp(char *line)
{
    size_t len = strlen(line);
    if (len > 0 && line[len - 1] == '\n') {
        line[len - 1] = '\0';
        return true;
    }
    return feof(stdin) != 0; /* last line of input without a newline */
}

/* Throw away the rest of an over-long input line. */
static void discard_rest_of_line(void)
{
    int c;
    while ((c = getchar()) != '\n' && c != EOF) {
    }
}

int main(int argc, char **argv)
{
    const char *host = CHAT_DEFAULT_HOST;
    uint16_t port = CHAT_DEFAULT_PORT;
    const char *nick = NULL;

    if (argc > 4 || (argc >= 3 && !net_parse_port(argv[2], &port))) {
        fprintf(stderr, "usage: %s [host] [port] [nickname]\n", argv[0]);
        return EXIT_FAILURE;
    }
    if (argc >= 2) {
        host = argv[1];
    }
    if (argc == 4) {
        nick = argv[3];
        if (!protocol_valid_name(nick)) {
            fprintf(stderr, "%s\n", protocol_status_str(PARSE_INVALID_NAME));
            return EXIT_FAILURE;
        }
    }

    signal(SIGPIPE, SIG_IGN);

    int fd = net_connect(host, port);
    if (fd < 0) {
        fprintf(stderr, "Could not connect to %s:%u. Is the server running?\n",
                host, (unsigned)port);
        return EXIT_FAILURE;
    }

    pthread_t receiver;
    int rc = pthread_create(&receiver, NULL, receiver_thread, &fd);
    if (rc != 0) {
        fprintf(stderr, "pthread_create: %s\n", strerror(rc));
        close(fd);
        return EXIT_FAILURE;
    }

    if (nick != NULL) {
        char cmd[CHAT_OUT_MAX];
        snprintf(cmd, sizeof cmd, "/nick %s", nick);
        (void)net_send_line(fd, cmd);
    }

    char line[CHAT_LINE_MAX + 2]; /* text + '\n' + '\0' */
    while (fgets(line, sizeof line, stdin) != NULL) {
        if (!chomp(line)) {
            discard_rest_of_line();
            fprintf(stderr, "! Message too long (max %d characters)\n", CHAT_LINE_MAX);
            continue;
        }
        Command cmd;
        bool is_quit = protocol_parse(line, &cmd) == PARSE_OK && cmd.type == CMD_QUIT;
        if (is_quit) {
            atomic_store(&g_quitting, true);
        }
        if (net_send_line(fd, line) != 0 || is_quit) {
            break;
        }
    }

    /* Ctrl-D (end of input) also means leaving. */
    if (!atomic_load(&g_quitting)) {
        atomic_store(&g_quitting, true);
        (void)net_send_line(fd, "/quit");
    }

    /* The server answers /quit by closing the connection, which ends the
     * receiver thread. shutdown() makes sure it ends even if it does not. */
    shutdown(fd, SHUT_WR);
    pthread_join(receiver, NULL);
    close(fd);
    return EXIT_SUCCESS;
}
