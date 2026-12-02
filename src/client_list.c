/**
 * @file client_list.c
 * @brief Mutex-protected table of connected clients. See client_list.h.
 */
#include "client_list.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "log.h"
#include "net.h"

/* All helpers below named *_locked expect the caller to hold list->lock. */

static bool valid_id(int id)
{
    return id >= 0 && id < CHAT_MAX_CLIENTS;
}

/* Id of the client called name, ignoring slot except_id; -1 if none. */
static int find_locked(const ClientList *list, const char *name, int except_id)
{
    for (int i = 0; i < CHAT_MAX_CLIENTS; i++) {
        if (i != except_id && list->slots[i].used &&
            strcasecmp(list->slots[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

void cl_init(ClientList *list)
{
    memset(list->slots, 0, sizeof list->slots);
    pthread_mutex_init(&list->lock, NULL);
}

void cl_destroy(ClientList *list)
{
    pthread_mutex_destroy(&list->lock);
}

int cl_add(ClientList *list, int fd)
{
    int id = -1;
    pthread_mutex_lock(&list->lock);
    for (int i = 0; i < CHAT_MAX_CLIENTS; i++) {
        if (!list->slots[i].used) {
            id = i;
            break;
        }
    }
    if (id >= 0) {
        ClientSlot *slot = &list->slots[id];
        slot->used = true;
        slot->fd = fd;
        /* "guest<id>" is unique unless a user already took that exact
         * name; in that case add a suffix until it is free. */
        snprintf(slot->name, sizeof slot->name, "guest%d", id);
        for (int n = 1; find_locked(list, slot->name, id) >= 0; n++) {
            snprintf(slot->name, sizeof slot->name, "guest%d_%d", id, n);
        }
    }
    pthread_mutex_unlock(&list->lock);
    return id;
}

void cl_remove(ClientList *list, int id)
{
    if (!valid_id(id)) {
        return;
    }
    pthread_mutex_lock(&list->lock);
    memset(&list->slots[id], 0, sizeof list->slots[id]);
    pthread_mutex_unlock(&list->lock);
}

ClResult cl_rename(ClientList *list, int id, const char *new_name)
{
    if (!valid_id(id) || new_name == NULL || strlen(new_name) > CHAT_NAME_MAX) {
        return CL_INVALID;
    }
    ClResult result = CL_OK;
    pthread_mutex_lock(&list->lock);
    if (!list->slots[id].used) {
        result = CL_INVALID;
    } else {
        if (find_locked(list, new_name, id) >= 0) {
            result = CL_NAME_TAKEN;
        } else {
            snprintf(list->slots[id].name, sizeof list->slots[id].name, "%s", new_name);
        }
    }
    pthread_mutex_unlock(&list->lock);
    return result;
}

bool cl_get_name(ClientList *list, int id, char *out, size_t cap)
{
    if (!valid_id(id) || out == NULL || cap == 0) {
        return false;
    }
    bool found = false;
    pthread_mutex_lock(&list->lock);
    if (list->slots[id].used) {
        snprintf(out, cap, "%s", list->slots[id].name);
        found = true;
    }
    pthread_mutex_unlock(&list->lock);
    return found;
}

size_t cl_count(ClientList *list)
{
    size_t count = 0;
    pthread_mutex_lock(&list->lock);
    for (int i = 0; i < CHAT_MAX_CLIENTS; i++) {
        if (list->slots[i].used) {
            count++;
        }
    }
    pthread_mutex_unlock(&list->lock);
    return count;
}

void cl_names(ClientList *list, char *out, size_t cap)
{
    if (out == NULL || cap == 0) {
        return;
    }
    out[0] = '\0';
    size_t used = 0;
    pthread_mutex_lock(&list->lock);
    for (int i = 0; i < CHAT_MAX_CLIENTS; i++) {
        if (!list->slots[i].used) {
            continue;
        }
        int written = snprintf(out + used, cap - used, "%s%s",
                               used == 0 ? "" : ", ", list->slots[i].name);
        if (written < 0 || (size_t)written >= cap - used) {
            out[used] = '\0'; /* drop the half-written name */
            break;
        }
        used += (size_t)written;
    }
    pthread_mutex_unlock(&list->lock);
}

void cl_broadcast(ClientList *list, int except_id, const char *line)
{
    pthread_mutex_lock(&list->lock);
    for (int i = 0; i < CHAT_MAX_CLIENTS; i++) {
        if (list->slots[i].used && i != except_id) {
            if (net_send_line(list->slots[i].fd, line) != 0) {
                /* The receiver's own thread will see the broken socket
                 * and clean up; here we only note it. */
                LOG_WARN("send to %s failed", list->slots[i].name);
            }
        }
    }
    pthread_mutex_unlock(&list->lock);
}

bool cl_send_to_name(ClientList *list, const char *name, const char *line)
{
    bool sent = false;
    pthread_mutex_lock(&list->lock);
    int id = find_locked(list, name, -1);
    if (id >= 0) {
        sent = net_send_line(list->slots[id].fd, line) == 0;
    }
    pthread_mutex_unlock(&list->lock);
    return sent;
}
