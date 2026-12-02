/*
 * client_list.c - The server's list of connected users.
 *
 * Every public function follows the same pattern:
 *     pthread_mutex_lock(&list->lock);
 *     ... read or change list->clients ...
 *     pthread_mutex_unlock(&list->lock);
 * so only one thread at a time can touch the list. See client_list.h.
 */
#include "client_list.h"

#include <stdio.h>
#include <string.h>
#include <strings.h> /* strcasecmp: compare strings ignoring case */

#include "log.h"
#include "net.h"

/* True if id is a valid slot number. */
static bool is_valid_id(int id)
{
    return id >= 0 && id < MAX_CLIENTS;
}

/* Find the user called name, ignoring the slot skip_id (-1 = ignore none).
 * Returns the id, or -1 if not found.
 * IMPORTANT: the caller must already hold list->lock. */
static int find_by_name(const ClientList *list, const char *name, int skip_id)
{
    for (int id = 0; id < MAX_CLIENTS; id++) {
        const Client *client = &list->clients[id];
        if (id != skip_id && client->in_use && strcasecmp(client->name, name) == 0) {
            return id;
        }
    }
    return -1;
}

void client_list_init(ClientList *list)
{
    memset(list->clients, 0, sizeof list->clients); /* every slot free */
    pthread_mutex_init(&list->lock, NULL);
}

void client_list_destroy(ClientList *list)
{
    pthread_mutex_destroy(&list->lock);
}

int client_list_add(ClientList *list, int socket)
{
    pthread_mutex_lock(&list->lock);

    /* Find the first free slot. */
    int new_id = -1;
    for (int id = 0; id < MAX_CLIENTS; id++) {
        if (!list->clients[id].in_use) {
            new_id = id;
            break;
        }
    }

    if (new_id != -1) {
        Client *client = &list->clients[new_id];
        client->in_use = true;
        client->socket = socket;
        snprintf(client->name, sizeof client->name, "guest%d", new_id);

        /* Someone could already have chosen "guest3" with /nick. In that
         * case try "guest3_1", "guest3_2", ... until the name is free. */
        for (int n = 1; find_by_name(list, client->name, new_id) != -1; n++) {
            snprintf(client->name, sizeof client->name, "guest%d_%d", new_id, n);
        }
    }

    pthread_mutex_unlock(&list->lock);
    return new_id;
}

void client_list_remove(ClientList *list, int id)
{
    if (!is_valid_id(id)) {
        return;
    }
    pthread_mutex_lock(&list->lock);
    memset(&list->clients[id], 0, sizeof list->clients[id]); /* slot free again */
    pthread_mutex_unlock(&list->lock);
}

RenameResult client_list_rename(ClientList *list, int id, const char *new_name)
{
    if (!is_valid_id(id) || new_name == NULL || strlen(new_name) > MAX_NAME_LENGTH) {
        return RENAME_INVALID;
    }

    pthread_mutex_lock(&list->lock);
    RenameResult result;
    if (!list->clients[id].in_use) {
        result = RENAME_INVALID;
    } else if (find_by_name(list, new_name, id) != -1) {
        result = RENAME_NAME_TAKEN; /* someone else already has it */
    } else {
        snprintf(list->clients[id].name, sizeof list->clients[id].name, "%s", new_name);
        result = RENAME_OK;
    }
    pthread_mutex_unlock(&list->lock);
    return result;
}

bool client_list_get_name(ClientList *list, int id, char *name_out, size_t size)
{
    if (!is_valid_id(id) || name_out == NULL || size == 0) {
        return false;
    }
    pthread_mutex_lock(&list->lock);
    bool found = list->clients[id].in_use;
    if (found) {
        snprintf(name_out, size, "%s", list->clients[id].name);
    }
    pthread_mutex_unlock(&list->lock);
    return found;
}

size_t client_list_count(ClientList *list)
{
    size_t count = 0;
    pthread_mutex_lock(&list->lock);
    for (int id = 0; id < MAX_CLIENTS; id++) {
        if (list->clients[id].in_use) {
            count++;
        }
    }
    pthread_mutex_unlock(&list->lock);
    return count;
}

void client_list_all_names(ClientList *list, char *names_out, size_t size)
{
    if (names_out == NULL || size == 0) {
        return;
    }
    names_out[0] = '\0';
    size_t used = 0; /* characters written so far */

    pthread_mutex_lock(&list->lock);
    for (int id = 0; id < MAX_CLIENTS; id++) {
        if (!list->clients[id].in_use) {
            continue;
        }
        const char *separator = (used == 0) ? "" : ", ";
        int written = snprintf(names_out + used, size - used, "%s%s",
                               separator, list->clients[id].name);
        if (written < 0 || (size_t)written >= size - used) {
            /* Not enough room: snprintf wrote half a name, so cut the
             * string back to the end of the last complete name. */
            names_out[used] = '\0';
            break;
        }
        used += (size_t)written;
    }
    pthread_mutex_unlock(&list->lock);
}

void client_list_send_to_all(ClientList *list, int skip_id, const char *line)
{
    pthread_mutex_lock(&list->lock);
    for (int id = 0; id < MAX_CLIENTS; id++) {
        Client *client = &list->clients[id];
        if (client->in_use && id != skip_id && !send_line(client->socket, line)) {
            /* That user's own thread will notice the broken connection
             * and remove them; here we only note it. */
            LOG_WARNING("could not send to %s", client->name);
        }
    }
    pthread_mutex_unlock(&list->lock);
}

bool client_list_send_to_one(ClientList *list, const char *name, const char *line)
{
    pthread_mutex_lock(&list->lock);
    int id = find_by_name(list, name, -1);
    bool sent = (id != -1) && send_line(list->clients[id].socket, line);
    pthread_mutex_unlock(&list->lock);
    return sent;
}

bool client_list_send_file(ClientList *list, const char *receiver, const char *sender,
                           const char *filename, const char *data, size_t size)
{
    char header[MAX_OUTPUT_LENGTH];
    snprintf(header, sizeof header, "/file %s %s %zu", sender, filename, size);

    pthread_mutex_lock(&list->lock);
    int id = find_by_name(list, receiver, -1);
    bool sent = false;
    if (id != -1) {
        int socket = list->clients[id].socket;
        sent = send_line(socket, header) && send_all_bytes(socket, data, size);
    }
    pthread_mutex_unlock(&list->lock);
    return sent;
}
