/*
 * config.h - All limits and default settings of the program, in one place.
 *
 * Every buffer size, every validation rule and every test uses these
 * constants, so changing a limit here changes it everywhere at once.
 */
#ifndef CONFIG_H
#define CONFIG_H

/* Where the server listens and where the client connects by default. */
#define DEFAULT_PORT 5555
#define DEFAULT_HOST "127.0.0.1"

/* How many users can be connected to the server at the same time. */
#define MAX_CLIENTS 32

/* Longest allowed nickname (without the '\0' at the end of the string). */
#define MAX_NAME_LENGTH 16

/* Longest allowed line of text, i.e. one chat message or one command. */
#define MAX_LINE_LENGTH 512

/* Size of a buffer for one outgoing line: the text plus a prefix such as
 * "[PM from alice] ". */
#define MAX_OUTPUT_LENGTH (MAX_LINE_LENGTH + 64)

/* Longest allowed file name (just the name, e.g. "notes.pdf", no folders). */
#define MAX_FILENAME_LENGTH 64

/* Largest file that can be sent: 10 MB. The server keeps the whole file
 * in memory while forwarding it, so this also limits memory use. */
#define MAX_FILE_SIZE (10 * 1024 * 1024)

/* Folder (relative to where the client runs) where received files go. */
#define DOWNLOAD_FOLDER "downloads"

/* How many connections may wait in the queue before the server calls
 * accept() on them. */
#define CONNECTION_QUEUE_LENGTH 16

#endif /* CONFIG_H */
