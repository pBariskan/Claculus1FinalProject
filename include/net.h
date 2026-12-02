/*
 * net.h - Small helpers around sockets (network connections).
 *
 * A socket is one end of a connection between two programs. Whatever one
 * side writes into it with send(), the other side reads with recv().
 * We use TCP, which guarantees that bytes arrive complete and in order.
 *
 * One thing TCP does NOT do is keep messages apart: if the client sends
 * "hello\n" and then "bye\n", the server may receive "hel", then
 * "lo\nbye\n". The LineReader below collects the incoming bytes and hands
 * them out again one complete line at a time.
 */
#ifndef NET_H
#define NET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Server side: create a socket that waits for connections on port.
 * Returns the socket, or -1 on error. */
int create_server_socket(uint16_t port);

/* Client side: connect to host:port (host can be a name or an IP).
 * Returns the socket, or -1 on error. */
int connect_to_server(const char *host, uint16_t port);

/* Send exactly size bytes. send() may send only part of the data in one
 * call, so this keeps calling it until everything is out.
 * Returns true on success. */
bool send_all_bytes(int socket, const char *data, size_t size);

/* Send a line of text followed by '\n'. Returns true on success. */
bool send_line(int socket, const char *line);

/* Turn text such as "5555" into a port number (1-65535).
 * Returns false if the text is not a valid port. */
bool parse_port(const char *text, uint16_t *port);

typedef enum {
    READ_OK,       /* got a complete line (or all requested bytes)     */
    READ_TOO_LONG, /* the line was longer than MAX_LINE_LENGTH; skipped */
    READ_CLOSED,   /* the other side closed the connection             */
    READ_ERROR     /* the connection failed                            */
} ReadResult;

/* Remembers bytes that arrived but do not form a complete line yet.
 * Use one LineReader per connection. */
typedef struct {
    char buffer[MAX_LINE_LENGTH + 2]; /* room for the text plus "\r\n" */
    size_t length;                    /* how many bytes are in buffer   */
    bool skipping_long_line;          /* throwing away a too-long line  */
} LineReader;

void line_reader_init(LineReader *reader);

/* Read the next line into line_out, without the "\n" (or "\r\n").
 * line_out must have room for MAX_LINE_LENGTH + 1 characters. */
ReadResult read_line(LineReader *reader, int socket, char *line_out);

/* Read exactly size raw bytes (the contents of a file) into data_out.
 * Bytes already waiting in the reader's buffer are used first. */
ReadResult read_bytes(LineReader *reader, int socket, char *data_out, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* NET_H */
