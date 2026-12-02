/*
 * client_list.h - The server's list of connected users.
 *
 * WHY A MUTEX: the server runs one thread per user, and all of those
 * threads read and change this list at the same time (someone joins,
 * someone renames, someone sends a message to everyone). If two threads
 * changed the list at the same moment, it could end up corrupted.
 * A mutex is a lock that only one thread can hold at a time: every
 * function below takes the lock first and releases it when done, so the
 * threads take turns. Callers never have to lock anything themselves.
 *
 * Each user gets a "slot" in a fixed-size array. The slot number (id)
 * stays the same for the whole connection, even if the user changes name.
 */
#ifndef CLIENT_LIST_H
#define CLIENT_LIST_H

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>

#include "config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* One connected user. */
typedef struct {
    bool in_use;                     /* false = this slot is free       */
    int socket;                      /* connection to this user         */
    char name[MAX_NAME_LENGTH + 1];  /* current nickname                */
} Client;

typedef struct {
    Client clients[MAX_CLIENTS];
    pthread_mutex_t lock; /* protects the clients array above */
} ClientList;

typedef enum {
    RENAME_OK,
    RENAME_NAME_TAKEN,
    RENAME_INVALID
} RenameResult;

void client_list_init(ClientList *list);
void client_list_destroy(ClientList *list);

/* Add a newly connected user with the name "guest<id>".
 * Returns the user's id, or -1 if the server is full. */
int client_list_add(ClientList *list, int socket);

/* Remove a user. Does not close the socket; the caller does that. */
void client_list_remove(ClientList *list, int id);

/* Change a user's name. Names are unique, ignoring upper/lower case,
 * so nobody can pretend to be "Alice" while "alice" is online. */
RenameResult client_list_rename(ClientList *list, int id, const char *new_name);

/* Copy a user's name into name_out. Returns false if id is not in use. */
bool client_list_get_name(ClientList *list, int id, char *name_out, size_t size);

/* How many users are connected. */
size_t client_list_count(ClientList *list);

/* Write "alice, bob, ..." into names_out (cut short safely if too long). */
void client_list_all_names(ClientList *list, char *names_out, size_t size);

/* Send a line to every user except skip_id (use -1 to skip nobody). */
void client_list_send_to_all(ClientList *list, int skip_id, const char *line);

/* Send a line to the user called name.
 * Returns false if there is no such user or sending failed. */
bool client_list_send_to_one(ClientList *list, const char *name, const char *line);

/* Send a file to the user called receiver: first the line
 * "/file <sender> <filename> <size>", then the file's bytes.
 * Both are sent while holding the lock, so no other message can get
 * between the header and the bytes. Returns false if there is no such
 * user or sending failed. */
bool client_list_send_file(ClientList *list, const char *receiver, const char *sender,
                           const char *filename, const char *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* CLIENT_LIST_H */
