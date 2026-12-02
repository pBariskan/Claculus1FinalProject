/**
 * @file net.h
 * @brief Thin wrappers over BSD sockets: listen, connect, send, read lines.
 *
 * TCP is a byte stream, not a message stream: one send() on one side can
 * arrive as several recv() calls on the other, or several sends as one
 * recv. LineReader rebuilds whole lines from that stream.
 */
#ifndef CHAT_NET_H
#define CHAT_NET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Open a TCP socket listening on @p port on all interfaces. -1 on error. */
int net_listen(uint16_t port);

/** Connect to @p host:@p port (name or IP). -1 on error. */
int net_connect(const char *host, uint16_t port);

/** Send all @p len bytes, retrying partial writes. 0 on success, -1 on error. */
int net_send_all(int fd, const char *buf, size_t len);

/** Send @p line followed by '\n'. 0 on success, -1 on error. */
int net_send_line(int fd, const char *line);

/** Parse a decimal port number 1..65535. False on anything else. */
bool net_parse_port(const char *text, uint16_t *out);

typedef enum {
    LR_LINE,     /**< a complete line was written to the output */
    LR_TOO_LONG, /**< a line longer than CHAT_LINE_MAX was dropped */
    LR_EOF,      /**< the peer closed the connection */
    LR_ERROR     /**< recv() failed */
} LrStatus;

/** Per-connection buffer that splits a byte stream into lines. */
typedef struct {
    char buf[CHAT_LINE_MAX + 2]; /* room for the text plus "\r\n" */
    size_t len;
    bool discarding; /* inside an over-long line, skipping to its end */
} LineReader;

void lr_init(LineReader *reader);

/**
 * Read the next line from @p fd into @p out (without "\n" or "\r\n").
 * @p cap must be at least CHAT_LINE_MAX + 1.
 */
LrStatus lr_read_line(LineReader *reader, int fd, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* CHAT_NET_H */
