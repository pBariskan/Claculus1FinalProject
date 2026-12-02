/**
 * @file log.h
 * @brief Tiny thread-safe logging macros (header only).
 *
 * Messages below CHAT_LOG_LEVEL are removed by the compiler, so debug
 * logging costs nothing in a normal build. Build with
 * -DCHAT_LOG_LEVEL=LOG_LVL_DEBUG to see everything.
 */
#ifndef CHAT_LOG_H
#define CHAT_LOG_H

#include <stdio.h>

#define LOG_LVL_DEBUG 0
#define LOG_LVL_INFO 1
#define LOG_LVL_WARN 2
#define LOG_LVL_ERROR 3

#ifndef CHAT_LOG_LEVEL
#define CHAT_LOG_LEVEL LOG_LVL_INFO
#endif

/* flockfile keeps the two fprintf calls of one message together when
 * several threads log at the same time. */
#define CHAT_LOG(level, tag, ...)                                   \
    do {                                                            \
        if ((level) >= CHAT_LOG_LEVEL) {                            \
            flockfile(stderr);                                      \
            fprintf(stderr, "[%s] %s: ", (tag), __func__);          \
            fprintf(stderr, __VA_ARGS__);                           \
            fputc('\n', stderr);                                    \
            funlockfile(stderr);                                    \
        }                                                           \
    } while (0)

#define LOG_DEBUG(...) CHAT_LOG(LOG_LVL_DEBUG, "DEBUG", __VA_ARGS__)
#define LOG_INFO(...) CHAT_LOG(LOG_LVL_INFO, "INFO", __VA_ARGS__)
#define LOG_WARN(...) CHAT_LOG(LOG_LVL_WARN, "WARN", __VA_ARGS__)
#define LOG_ERROR(...) CHAT_LOG(LOG_LVL_ERROR, "ERROR", __VA_ARGS__)

#endif /* CHAT_LOG_H */
