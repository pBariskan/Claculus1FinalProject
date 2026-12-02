/*
 * net.c - Socket helpers and the LineReader. See net.h.
 */
#include "net.h"

#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include "log.h"

/* ---------------------------------------------------------------------
 * Opening connections
 * ------------------------------------------------------------------ */

int create_server_socket(uint16_t port)
{
    /* 1. socket(): create the socket. AF_INET = IPv4, SOCK_STREAM = TCP. */
    int server_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (server_socket < 0) {
        LOG_ERROR("socket: %s", strerror(errno));
        return -1;
    }

    /* Allow restarting the server right away on the same port, instead
     * of waiting about a minute for the operating system to free it. */
    int enable = 1;
    setsockopt(server_socket, SOL_SOCKET, SO_REUSEADDR, &enable, sizeof enable);

    /* 2. bind(): attach the socket to our port, on every network
     *    interface (INADDR_ANY), so other computers can connect too. */
    struct sockaddr_in address;
    memset(&address, 0, sizeof address);
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port); /* htons: to network byte order */

    if (bind(server_socket, (struct sockaddr *)&address, sizeof address) != 0) {
        LOG_ERROR("cannot use port %u: %s", (unsigned)port, strerror(errno));
        close(server_socket);
        return -1;
    }

    /* 3. listen(): start accepting connection requests. */
    if (listen(server_socket, CONNECTION_QUEUE_LENGTH) != 0) {
        LOG_ERROR("listen: %s", strerror(errno));
        close(server_socket);
        return -1;
    }
    return server_socket;
}

int connect_to_server(const char *host, uint16_t port)
{
    char port_text[8];
    snprintf(port_text, sizeof port_text, "%u", (unsigned)port);

    /* getaddrinfo turns a host name such as "localhost" into one or more
     * addresses we can connect to. */
    struct addrinfo hints;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;     /* IPv4 or IPv6 */
    hints.ai_socktype = SOCK_STREAM; /* TCP          */

    struct addrinfo *addresses = NULL;
    int error = getaddrinfo(host, port_text, &hints, &addresses);
    if (error != 0) {
        LOG_ERROR("cannot find host %s: %s", host, gai_strerror(error));
        return -1;
    }

    /* Try each address until one works. */
    int client_socket = -1;
    for (struct addrinfo *a = addresses; a != NULL; a = a->ai_next) {
        client_socket = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (client_socket < 0) {
            continue;
        }
        if (connect(client_socket, a->ai_addr, a->ai_addrlen) == 0) {
            break; /* connected */
        }
        close(client_socket);
        client_socket = -1;
    }
    freeaddrinfo(addresses);
    return client_socket;
}

/* ---------------------------------------------------------------------
 * Sending
 * ------------------------------------------------------------------ */

bool send_all_bytes(int socket, const char *data, size_t size)
{
    while (size > 0) {
        ssize_t sent = send(socket, data, size, 0);
        if (sent < 0) {
            if (errno == EINTR) {
                continue; /* interrupted by a signal: just try again */
            }
            return false;
        }
        data += sent; /* move past what was sent */
        size -= (size_t)sent;
    }
    return true;
}

bool send_line(int socket, const char *line)
{
    return send_all_bytes(socket, line, strlen(line)) && send_all_bytes(socket, "\n", 1);
}

bool parse_port(const char *text, uint16_t *port)
{
    if (text == NULL || *text == '\0' || port == NULL) {
        return false;
    }
    char *end = NULL;
    errno = 0;
    long value = strtol(text, &end, 10);
    /* *end != '\0' means there were non-digits, like "80x". */
    if (errno != 0 || *end != '\0' || value < 1 || value > 65535) {
        return false;
    }
    *port = (uint16_t)value;
    return true;
}

/* ---------------------------------------------------------------------
 * Receiving
 * ------------------------------------------------------------------ */

void line_reader_init(LineReader *reader)
{
    reader->length = 0;
    reader->skipping_long_line = false;
}

/* Remove the first count bytes from the reader's buffer. */
static void remove_from_buffer(LineReader *reader, size_t count)
{
    memmove(reader->buffer, reader->buffer + count, reader->length - count);
    reader->length -= count;
}

/* Wait for more bytes from the socket and add them to the buffer. */
static ReadResult fill_buffer(LineReader *reader, int socket)
{
    for (;;) {
        ssize_t received = recv(socket, reader->buffer + reader->length,
                                sizeof reader->buffer - reader->length, 0);
        if (received > 0) {
            reader->length += (size_t)received;
            return READ_OK;
        }
        if (received == 0) {
            return READ_CLOSED; /* recv() returns 0 when the other side closed */
        }
        if (errno != EINTR) {
            return READ_ERROR;
        }
    }
}

ReadResult read_line(LineReader *reader, int socket, char *line_out)
{
    for (;;) {
        /* Is there a complete line in the buffer already? */
        char *newline = memchr(reader->buffer, '\n', reader->length);
        if (newline != NULL) {
            size_t line_length = (size_t)(newline - reader->buffer);
            size_t text_length = line_length;
            if (text_length > 0 && reader->buffer[text_length - 1] == '\r') {
                text_length--; /* Windows-style "\r\n" line ending */
            }

            bool too_long = reader->skipping_long_line || text_length > MAX_LINE_LENGTH;
            if (!too_long) {
                memcpy(line_out, reader->buffer, text_length);
                line_out[text_length] = '\0';
            }
            remove_from_buffer(reader, line_length + 1); /* +1 for the '\n' */
            reader->skipping_long_line = false;
            return too_long ? READ_TOO_LONG : READ_OK;
        }

        /* Buffer full but still no '\n': the line is too long to keep.
         * Throw the bytes away and skip everything until the next '\n',
         * instead of writing past the end of the buffer. */
        if (reader->length == sizeof reader->buffer) {
            reader->skipping_long_line = true;
            reader->length = 0;
        }

        ReadResult result = fill_buffer(reader, socket);
        if (result != READ_OK) {
            return result;
        }
    }
}

ReadResult read_bytes(LineReader *reader, int socket, char *data_out, size_t size)
{
    /* First use the bytes that already arrived together with the line
     * before them and are still waiting in the buffer. */
    size_t from_buffer = (reader->length < size) ? reader->length : size;
    memcpy(data_out, reader->buffer, from_buffer);
    remove_from_buffer(reader, from_buffer);

    /* Then read the rest directly from the socket. */
    size_t received_total = from_buffer;
    while (received_total < size) {
        ssize_t received = recv(socket, data_out + received_total, size - received_total, 0);
        if (received == 0) {
            return READ_CLOSED;
        }
        if (received < 0) {
            if (errno == EINTR) {
                continue;
            }
            return READ_ERROR;
        }
        received_total += (size_t)received;
    }
    return READ_OK;
}
