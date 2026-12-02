/**
 * @file client_list.h
 * @brief The server's table of connected users, safe to use from many threads.
 *
 * Every function takes the list's mutex, so callers never lock by hand.
 * A client is identified by its slot id (0..CHAT_MAX_CLIENTS-1), which
 * stays the same for the whole connection even if the user renames.
 */
#ifndef CHAT_CLIENT_LIST_H
#define CHAT_CLIENT_LIST_H

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>

#include "config.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool used;
    int fd;
    char name[CHAT_NAME_MAX + 1];
} ClientSlot;

typedef struct {
    ClientSlot slots[CHAT_MAX_CLIENTS];
    pthread_mutex_t lock;
} ClientList;

typedef enum {
    CL_OK,
    CL_NAME_TAKEN,
    CL_INVALID
} ClResult;

void cl_init(ClientList *list);
void cl_destroy(ClientList *list);

/**
 * Register a connected socket under a default name "guest<id>".
 * @return the slot id, or -1 if the server is full.
 */
int cl_add(ClientList *list, int fd);

/** Free a slot. Does not close the socket: the owner of the fd does that. */
void cl_remove(ClientList *list, int id);

/** Rename client @p id. Names are unique, compared case-insensitively. */
ClResult cl_rename(ClientList *list, int id, const char *new_name);

/** Copy the name of client @p id into @p out. False if @p id is not in use. */
bool cl_get_name(ClientList *list, int id, char *out, size_t cap);

/** Number of connected clients. */
size_t cl_count(ClientList *list);

/** Write "alice, bob, ..." into @p out (truncated safely to @p cap). */
void cl_names(ClientList *list, char *out, size_t cap);

/** Send @p line plus '\n' to every client except @p except_id (-1 = nobody). */
void cl_broadcast(ClientList *list, int except_id, const char *line);

/**
 * Send @p line plus '\n' to the client called @p name.
 * @return false if no such client exists or the send failed.
 */
bool cl_send_to_name(ClientList *list, const char *name, const char *line);

#ifdef __cplusplus
}
#endif

#endif /* CHAT_CLIENT_LIST_H */
