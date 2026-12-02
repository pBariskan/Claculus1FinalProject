/*
 * client.c - The chat program each user runs.
 *
 * Usage: chat_client [host] [port] [nickname]
 *
 * WHY TWO THREADS: two things can happen at any moment, and each one
 * makes the program wait:
 *
 *   main thread       waits for the user to type a line (fgets), then
 *                     sends it to the server.
 *   receiver thread   waits for the server (read_line), then prints what
 *                     arrived or saves a received file.
 *
 * With only one thread, a message from someone else could only appear
 * after you pressed Enter, because the program would be stuck in fgets().
 */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "config.h"
#include "net.h"
#include "protocol.h"

/* Set to true by the main thread just before it leaves on purpose, so the
 * receiver thread knows that the coming disconnect is expected.
 * "atomic" makes it safe to read and write from two threads at once. */
static atomic_bool user_is_quitting = false;

/* ---------------------------------------------------------------------
 * Receiving (runs in the receiver thread)
 * ------------------------------------------------------------------ */

/* The server announced a file with "/file <sender> <filename> <size>";
 * read its bytes and save them in the downloads folder. */
static bool receive_file(LineReader *reader, int socket, const Command *file_info)
{
    char *data = malloc(file_info->file_size + 1); /* +1: never malloc(0) */
    if (data == NULL) {
        return false;
    }
    if (read_bytes(reader, socket, data, file_info->file_size) != READ_OK) {
        free(data);
        return false;
    }

    /* Create the folder if it does not exist yet (EEXIST = already there). */
    if (mkdir(DOWNLOAD_FOLDER, 0755) != 0 && errno != EEXIST) {
        printf("! Could not create the %s folder\n", DOWNLOAD_FOLDER);
        free(data);
        return true; /* the connection itself is fine */
    }

    /* file_info->filename was checked by parse_command(), so it cannot
     * contain '/' or start with '.', and the file stays inside the folder. */
    char path[sizeof DOWNLOAD_FOLDER + MAX_FILENAME_LENGTH + 2];
    snprintf(path, sizeof path, "%s/%s", DOWNLOAD_FOLDER, file_info->filename);

    FILE *file = fopen(path, "wb");
    if (file != NULL && fwrite(data, 1, file_info->file_size, file) == file_info->file_size) {
        printf("* Received %s (%zu bytes) from %s, saved as %s\n", file_info->filename,
               file_info->file_size, file_info->target_name, path);
    } else {
        printf("! Could not save %s\n", path);
    }
    if (file != NULL) {
        fclose(file);
    }
    free(data);
    return true;
}

static void *receiver_thread(void *argument)
{
    int socket = *(int *)argument;
    LineReader reader;
    line_reader_init(&reader);
    char line[MAX_LINE_LENGTH + 1];

    for (;;) {
        ReadResult result = read_line(&reader, socket, line);
        if (result == READ_CLOSED || result == READ_ERROR) {
            break;
        }
        if (result != READ_OK) {
            continue; /* the server never sends too-long lines */
        }

        /* A line starting with "/file" means file bytes follow. Normal
         * chat lines from the server start with '*', '!' or '['. */
        Command command;
        if (parse_command(line, &command) == PARSE_OK && command.type == CMD_FILE) {
            if (!receive_file(&reader, socket, &command)) {
                break;
            }
        } else {
            printf("%s\n", line);
        }
        fflush(stdout); /* show it now, even without a newline from the user */
    }

    if (!atomic_load(&user_is_quitting)) {
        /* The server went away by itself. The main thread is stuck
         * waiting in fgets(), so end the whole program from here. */
        printf("* Disconnected from server\n");
        exit(EXIT_SUCCESS);
    }
    return NULL;
}

/* ---------------------------------------------------------------------
 * Sending a file (runs in the main thread)
 * ------------------------------------------------------------------ */

/* Handle "/send <name> <path>": read the file from disk and send it as
 * "/file <name> <filename> <size>" followed by the bytes. */
static void send_file(int socket, const char *arguments)
{
    /* Split arguments into the receiver's name and the file path. */
    char receiver[MAX_NAME_LENGTH + 1];
    const char *path = arguments;
    while (*path == ' ') {
        path++;
    }
    size_t name_length = strcspn(path, " ");
    if (name_length == 0 || name_length > MAX_NAME_LENGTH) {
        printf("! Usage: /send <name> <file>\n");
        return;
    }
    memcpy(receiver, path, name_length);
    receiver[name_length] = '\0';
    path += name_length;
    while (*path == ' ') {
        path++;
    }
    if (!is_valid_name(receiver) || *path == '\0') {
        printf("! Usage: /send <name> <file>\n");
        return;
    }

    /* The receiver only gets the file's name, not its folders. */
    const char *last_slash = strrchr(path, '/');
    const char *filename = (last_slash != NULL) ? last_slash + 1 : path;
    if (!is_valid_filename(filename)) {
        printf("! %s\n", parse_error_message(PARSE_INVALID_FILENAME));
        return;
    }

    /* "~/Desktop/a.pdf" means a file in the user's home folder. The shell
     * normally expands "~", but here we read the path ourselves. */
    char full_path[1024];
    const char *home = getenv("HOME");
    if (strncmp(path, "~/", 2) == 0 && home != NULL) {
        snprintf(full_path, sizeof full_path, "%s/%s", home, path + 2);
        path = full_path;
    }

    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        printf("! Cannot open %s: %s\n", path, strerror(errno));
        return;
    }

    /* Find the size: jump to the end and ask where we are. */
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    rewind(file);
    if (size < 0 || size > MAX_FILE_SIZE) {
        printf("! The file must be at most %d MB\n", MAX_FILE_SIZE / (1024 * 1024));
        fclose(file);
        return;
    }

    char *data = malloc((size_t)size + 1);
    bool read_ok = data != NULL && fread(data, 1, (size_t)size, file) == (size_t)size;
    fclose(file);
    if (!read_ok) {
        printf("! Cannot read %s\n", path);
        free(data);
        return;
    }

    char header[MAX_OUTPUT_LENGTH];
    snprintf(header, sizeof header, "/file %s %s %ld", receiver, filename, size);
    if (!send_line(socket, header) || !send_all_bytes(socket, data, (size_t)size)) {
        printf("! Sending failed\n");
    }
    free(data);
}

/* ---------------------------------------------------------------------
 * Main: connect, start the receiver, then send what the user types
 * ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
    const char *host = DEFAULT_HOST;
    uint16_t port = DEFAULT_PORT;
    const char *nickname = NULL;

    if (argc > 4 || (argc >= 3 && !parse_port(argv[2], &port))) {
        fprintf(stderr, "usage: %s [host] [port] [nickname]\n", argv[0]);
        return EXIT_FAILURE;
    }
    if (argc >= 2) {
        host = argv[1];
    }
    if (argc == 4) {
        nickname = argv[3];
        if (!is_valid_name(nickname)) {
            fprintf(stderr, "%s\n", parse_error_message(PARSE_INVALID_NAME));
            return EXIT_FAILURE;
        }
    }

    signal(SIGPIPE, SIG_IGN); /* see the same line in server.c */

    int socket = connect_to_server(host, port);
    if (socket < 0) {
        fprintf(stderr, "Could not connect to %s:%u. Is the server running?\n",
                host, (unsigned)port);
        return EXIT_FAILURE;
    }

    pthread_t receiver;
    int error = pthread_create(&receiver, NULL, receiver_thread, &socket);
    if (error != 0) {
        fprintf(stderr, "Cannot start thread: %s\n", strerror(error));
        close(socket);
        return EXIT_FAILURE;
    }

    if (nickname != NULL) {
        char command[MAX_OUTPUT_LENGTH];
        snprintf(command, sizeof command, "/nick %s", nickname);
        send_line(socket, command);
    }

    char line[MAX_LINE_LENGTH + 2]; /* text + '\n' + '\0' */
    while (fgets(line, sizeof line, stdin) != NULL) {
        /* fgets keeps the '\n'. No '\n' means the line did not fit. */
        size_t length = strlen(line);
        if (length > 0 && line[length - 1] == '\n') {
            line[length - 1] = '\0';
        } else if (!feof(stdin)) {
            int c;
            while ((c = getchar()) != '\n' && c != EOF) {
                /* throw away the rest of the too-long line */
            }
            printf("! Message too long (max %d characters)\n", MAX_LINE_LENGTH);
            continue;
        }

        if (strncmp(line, "/send ", 6) == 0) {
            send_file(socket, line + 6);
            continue;
        }
        if (strncmp(line, "/file", 5) == 0) {
            /* Typed by hand, the server would wait for file bytes that
             * never come. Only send_file() may create this command. */
            printf("! Use /send <name> <file> to send a file\n");
            continue;
        }

        Command command;
        bool is_quit = parse_command(line, &command) == PARSE_OK && command.type == CMD_QUIT;
        if (is_quit) {
            atomic_store(&user_is_quitting, true);
        }
        if (!send_line(socket, line) || is_quit) {
            break;
        }
    }

    /* End of input (Ctrl-D) also means leaving. */
    if (!atomic_load(&user_is_quitting)) {
        atomic_store(&user_is_quitting, true);
        send_line(socket, "/quit");
    }

    /* The server answers /quit by closing the connection, which ends the
     * receiver thread. shutdown() tells the server we will send nothing
     * more; then we wait for the receiver thread to finish. */
    shutdown(socket, SHUT_WR);
    pthread_join(receiver, NULL);
    close(socket);
    return EXIT_SUCCESS;
}
