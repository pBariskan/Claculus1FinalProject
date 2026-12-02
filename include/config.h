/**
 * @file config.h
 * @brief Compile-time limits and defaults shared by server, client and tests.
 *
 * Every limit lives here so that buffers, validation and tests all agree.
 * Any value can be overridden at build time, e.g. -DCHAT_MAX_CLIENTS=64.
 */
#ifndef CHAT_CONFIG_H
#define CHAT_CONFIG_H

#ifndef CHAT_DEFAULT_PORT
#define CHAT_DEFAULT_PORT 5555
#endif

#ifndef CHAT_DEFAULT_HOST
#define CHAT_DEFAULT_HOST "127.0.0.1"
#endif

/** Maximum number of users connected at the same time. */
#ifndef CHAT_MAX_CLIENTS
#define CHAT_MAX_CLIENTS 32
#endif

/** Maximum length of a nickname, without the terminating '\0'. */
#ifndef CHAT_NAME_MAX
#define CHAT_NAME_MAX 16
#endif

/** Maximum length of one protocol line, without the trailing newline. */
#ifndef CHAT_LINE_MAX
#define CHAT_LINE_MAX 512
#endif

/** Size of a buffer that holds one formatted outgoing line plus a prefix. */
#define CHAT_OUT_MAX (CHAT_LINE_MAX + 64)

/** Pending connections the kernel queues before accept(). */
#define CHAT_BACKLOG 16

#endif /* CHAT_CONFIG_H */
