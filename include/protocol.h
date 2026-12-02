/**
 * @file protocol.h
 * @brief Turns one line typed by a user into a validated Command.
 *
 * This module does no networking and no I/O, so it can be unit tested on
 * its own. Everything a user sends passes through protocol_parse() before
 * the server acts on it: this is where untrusted input is checked.
 *
 * Grammar (one command per line):
 *   <text>               say <text> to everyone
 *   /nick <name>         change your name
 *   /msg <name> <text>   private message
 *   /list                list connected users
 *   /help                show the commands
 *   /quit                leave the chat
 */
#ifndef CHAT_PROTOCOL_H
#define CHAT_PROTOCOL_H

#include <stdbool.h>

#include "config.h"

#ifdef __cplusplus
extern "C" {
#endif

/** What the user asked for. */
typedef enum {
    CMD_SAY,
    CMD_NICK,
    CMD_MSG,
    CMD_LIST,
    CMD_HELP,
    CMD_QUIT
} CommandType;

/** Result of parsing one line. Everything except PARSE_OK is a user error. */
typedef enum {
    PARSE_OK,
    PARSE_EMPTY,
    PARSE_TOO_LONG,
    PARSE_UNKNOWN_COMMAND,
    PARSE_MISSING_ARGUMENT,
    PARSE_INVALID_NAME
} ParseStatus;

/** A parsed command. Unused fields are empty strings. */
typedef struct {
    CommandType type;
    char target[CHAT_NAME_MAX + 1]; /**< name for /nick and /msg */
    char text[CHAT_LINE_MAX + 1];   /**< message for say and /msg */
} Command;

/**
 * Parse one line (without its newline) into @p out.
 * Leading and trailing whitespace is ignored; message text is sanitized.
 * @p out is only meaningful when the result is PARSE_OK.
 */
ParseStatus protocol_parse(const char *line, Command *out);

/** True if @p name is 1..CHAT_NAME_MAX characters of [A-Za-z0-9_-]. */
bool protocol_valid_name(const char *name);

/** Replace every control character in @p text with '?', in place. */
void protocol_sanitize(char *text);

/** Human-readable explanation of a parse status, for error replies. */
const char *protocol_status_str(ParseStatus status);

#ifdef __cplusplus
}
#endif

#endif /* CHAT_PROTOCOL_H */
