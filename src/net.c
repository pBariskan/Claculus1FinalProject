/**
 * @file net.c
 * @brief Socket helpers and the line reader. See net.h.
 */
#include "net.h"

#include <errno.h>
#include <limits.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include "log.h"

int net_listen(uint16_t port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        LOG_ERROR("socket: %s", strerror(errno));
        return -1;
    }

    /* Lets the server restart right away instead of waiting for the old
     * port to be released by the operating system. */
    int yes = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes) != 0) {
        LOG_WARN("setsockopt(SO_REUSEADDR): %s", strerror(errno));
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof addr) != 0) {
        LOG_ERROR("bind port %u: %s", (unsigned)port, strerror(errno));
        close(fd);
        return -1;
    }
    if (listen(fd, CHAT_BACKLOG) != 0) {
        LOG_ERROR("listen: %s", strerror(errno));
        close(fd);
        return -1;
    }
    return fd;
}

int net_connect(const char *host, uint16_t port)
{
    char port_str[8];
    snprintf(port_str, sizeof port_str, "%u", (unsigned)port);

    struct addrinfo hints;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *results = NULL;
    int rc = getaddrinfo(host, port_str, &hints, &results);
    if (rc != 0) {
        LOG_ERROR("cannot resolve %s: %s", host, gai_strerror(rc));
        return -1;
    }

    int fd = -1;
    for (struct addrinfo *ai = results; ai != NULL; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) {
            continue;
        }
        if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) {
            break;
        }
        close(fd);
        fd = -1;
    }
    freeaddrinfo(results);

    if (fd < 0) {
        LOG_ERROR("cannot connect to %s:%u", host, (unsigned)port);
    }
    return fd;
}

int net_send_all(int fd, const char *buf, size_t len)
{
    while (len > 0) {
        ssize_t n = send(fd, buf, len, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        buf += n;
        len -= (size_t)n;
    }
    return 0;
}

int net_send_line(int fd, const char *line)
{
    if (net_send_all(fd, line, strlen(line)) != 0) {
        return -1;
    }
    return net_send_all(fd, "\n", 1);
}

bool net_parse_port(const char *text, uint16_t *out)
{
    if (text == NULL || *text == '\0' || out == NULL) {
        return false;
    }
    char *end = NULL;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (errno != 0 || *end != '\0' || value < 1 || value > 65535) {
        return false;
    }
    *out = (uint16_t)value;
    return true;
}

void lr_init(LineReader *reader)
{
    reader->len = 0;
    reader->discarding = false;
}

/* Remove the first n bytes from the buffer. */
static void consume(LineReader *reader, size_t n)
{
    memmove(reader->buf, reader->buf + n, reader->len - n);
    reader->len -= n;
}

LrStatus lr_read_line(LineReader *reader, int fd, char *out, size_t cap)
{
    for (;;) {
        char *newline = memchr(reader->buf, '\n', reader->len);
        if (newline != NULL) {
            size_t line_len = (size_t)(newline - reader->buf);
            size_t text_len = line_len;
            if (text_len > 0 && reader->buf[text_len - 1] == '\r') {
                text_len--;
            }
            bool was_discarding = reader->discarding;
            reader->discarding = false;
            if (was_discarding || text_len > CHAT_LINE_MAX || text_len >= cap) {
                consume(reader, line_len + 1);
                return LR_TOO_LONG;
            }
            memcpy(out, reader->buf, text_len);
            out[text_len] = '\0';
            consume(reader, line_len + 1);
            return LR_LINE;
        }

        if (reader->len == sizeof reader->buf) {
            /* Buffer full and still no newline: the line is too long.
             * Drop what we have and skip until the next newline. */
            reader->discarding = true;
            reader->len = 0;
        }

        ssize_t n = recv(fd, reader->buf + reader->len,
                         sizeof reader->buf - reader->len, 0);
        if (n == 0) {
            return LR_EOF;
        }
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return LR_ERROR;
        }
        reader->len += (size_t)n;
    }
}
