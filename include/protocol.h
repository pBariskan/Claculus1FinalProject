/*
 * protocol.h - Understanding what a user typed.
 *
 * Every line that arrives at the server goes through parse_command() first.
 * It checks the line and turns it into a Command struct. The rest of the
 * server only ever works with a checked Command, never with raw text, so
 * all input validation lives in this one module.
 *
 * This module does not use the network at all, which makes it easy to test.
 *
 * The commands (one per line):
 *
 *   <text>                         send <text> to everyone
 *   /nick <name>                   change your name
 *   /msg <name> <text>             private message to one user
 *   /list                          show who is online
 *   /help                          show the commands
 *   /quit                          leave the chat
 *   /file <name> <filename> <size> a file follows: exactly <size> bytes
 *                                  come right after this line
 *
 * The user never types /file directly: the client types it for them when
 * they use "/send <name> <path>" (see client.c).
 */
#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>

#include "config.h"

#ifdef __cplusplus
extern "C" { /* lets the C++ test files call these C functions */
#endif

/* What the user wants to do. */
typedef enum {
    CMD_SAY,  /* message to everyone  */
    CMD_NICK, /* change name          */
    CMD_MSG,  /* private message      */
    CMD_LIST, /* who is online        */
    CMD_HELP, /* show commands        */
    CMD_QUIT, /* leave                */
    CMD_FILE  /* a file is following  */
} CommandType;

/* Result of parse_command(). Everything except PARSE_OK is a user mistake. */
typedef enum {
    PARSE_OK,
    PARSE_EMPTY_LINE,
    PARSE_LINE_TOO_LONG,
    PARSE_UNKNOWN_COMMAND,
    PARSE_MISSING_ARGUMENT,
    PARSE_INVALID_NAME,
    PARSE_INVALID_FILENAME,
    PARSE_INVALID_FILE_SIZE
} ParseResult;

/* A checked command. Fields a command does not use are left empty/zero. */
typedef struct {
    CommandType type;
    char target_name[MAX_NAME_LENGTH + 1];  /* /nick, /msg, /file */
    char text[MAX_LINE_LENGTH + 1];         /* say, /msg          */
    char filename[MAX_FILENAME_LENGTH + 1]; /* /file              */
    size_t file_size;                       /* /file              */
} Command;

/* Check one line (without its '\n') and fill in *command.
 * *command is only meaningful when the result is PARSE_OK. */
ParseResult parse_command(const char *line, Command *command);

/* A name is 1 to MAX_NAME_LENGTH letters, digits, '_' or '-'. */
bool is_valid_name(const char *name);

/* A file name is 1 to MAX_FILENAME_LENGTH letters, digits, '.', '_' or
 * '-', and does not start with '.'. This blocks names like "../secret"
 * that would let a sender write outside the downloads folder. */
bool is_valid_filename(const char *filename);

/* Replace characters such as ESC or BEL with '?', so nobody can send
 * codes that clear or recolor other people's terminals. */
void remove_control_characters(char *text);

/* A short explanation of a ParseResult, sent back to the user. */
const char *parse_error_message(ParseResult result);

#ifdef __cplusplus
}
#endif

#endif /* PROTOCOL_H */
