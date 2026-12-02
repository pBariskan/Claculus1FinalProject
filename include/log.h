/*
 * log.h - Macros for printing status messages from the server.
 *
 * Usage:  LOG_INFO("user %s joined", name);
 * Output: [INFO] handle_client: user alice joined
 *
 * __func__ is filled in by the compiler with the name of the function the
 * macro is used in, so every message says where it came from.
 *
 * Several threads may log at the same time. flockfile()/funlockfile()
 * lock the output stream so that two messages never get mixed together.
 */
#ifndef LOG_H
#define LOG_H

#include <stdio.h>

#define LOG_MESSAGE(tag, ...)                                \
    do {                                                     \
        flockfile(stderr);                                   \
        fprintf(stderr, "[%s] %s: ", (tag), __func__);       \
        fprintf(stderr, __VA_ARGS__);                        \
        fputc('\n', stderr);                                 \
        funlockfile(stderr);                                 \
    } while (0)

#define LOG_INFO(...) LOG_MESSAGE("INFO", __VA_ARGS__)
#define LOG_WARNING(...) LOG_MESSAGE("WARNING", __VA_ARGS__)
#define LOG_ERROR(...) LOG_MESSAGE("ERROR", __VA_ARGS__)

#endif /* LOG_H */
