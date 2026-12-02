/**
 * @file protocol.c
 * @brief Parsing and validation of user input. See protocol.h.
 */
#include "protocol.h"

#include <assert.h>
#include <ctype.h>
#include <string.h>

/* Copy src into a buffer of size cap, always NUL-terminating. */
static void copy_str(char *dst, size_t cap, const char *src, size_t len)
{
    if (len >= cap) {
        len = cap - 1;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static const char *skip_spaces(const char *s)
{
    while (*s != '\0' && isspace((unsigned char)*s)) {
        s++;
    }
    return s;
}

/* Length of s once trailing whitespace is ignored. */
static size_t trimmed_len(const char *s)
{
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        len--;
    }
    return len;
}

/* Length of the first word of s (up to whitespace or end). */
static size_t word_len(const char *s)
{
    size_t len = 0;
    while (s[len] != '\0' && !isspace((unsigned char)s[len])) {
        len++;
    }
    return len;
}

bool protocol_valid_name(const char *name)
{
    if (name == NULL) {
        return false;
    }
    size_t len = strlen(name);
    if (len == 0 || len > CHAT_NAME_MAX) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)name[i];
        if (!isalnum(c) && c != '_' && c != '-') {
            return false;
        }
    }
    return true;
}

void protocol_sanitize(char *text)
{
    if (text == NULL) {
        return;
    }
    for (; *text != '\0'; text++) {
        if (iscntrl((unsigned char)*text)) {
            *text = '?';
        }
    }
}

/* Parse the arguments of "/nick <name>". */
static ParseStatus parse_nick(const char *args, Command *out)
{
    size_t len = trimmed_len(args);
    if (len == 0) {
        return PARSE_MISSING_ARGUMENT;
    }
    if (len > CHAT_NAME_MAX) {
        return PARSE_INVALID_NAME;
    }
    copy_str(out->target, sizeof out->target, args, len);
    if (!protocol_valid_name(out->target)) {
        return PARSE_INVALID_NAME;
    }
    out->type = CMD_NICK;
    return PARSE_OK;
}

/* Parse the arguments of "/msg <name> <text>". */
static ParseStatus parse_msg(const char *args, Command *out)
{
    size_t name_len = word_len(args);
    if (name_len == 0) {
        return PARSE_MISSING_ARGUMENT;
    }
    if (name_len > CHAT_NAME_MAX) {
        return PARSE_INVALID_NAME;
    }
    copy_str(out->target, sizeof out->target, args, name_len);
    if (!protocol_valid_name(out->target)) {
        return PARSE_INVALID_NAME;
    }

    const char *text = skip_spaces(args + name_len);
    size_t text_len = trimmed_len(text);
    if (text_len == 0) {
        return PARSE_MISSING_ARGUMENT;
    }
    copy_str(out->text, sizeof out->text, text, text_len);
    protocol_sanitize(out->text);
    out->type = CMD_MSG;
    return PARSE_OK;
}

ParseStatus protocol_parse(const char *line, Command *out)
{
    assert(line != NULL && out != NULL); /* programmer error, not user error */

    memset(out, 0, sizeof *out);

    if (strlen(line) > CHAT_LINE_MAX) {
        return PARSE_TOO_LONG;
    }

    const char *start = skip_spaces(line);
    size_t len = trimmed_len(start);
    if (len == 0) {
        return PARSE_EMPTY;
    }

    if (start[0] != '/') {
        copy_str(out->text, sizeof out->text, start, len);
        protocol_sanitize(out->text);
        out->type = CMD_SAY;
        return PARSE_OK;
    }

    size_t cmd_len = word_len(start);
    const char *args = skip_spaces(start + cmd_len);

#define IS_CMD(name) (cmd_len == sizeof(name) - 1 && strncmp(start, (name), cmd_len) == 0)
    if (IS_CMD("/nick")) {
        return parse_nick(args, out);
    }
    if (IS_CMD("/msg")) {
        return parse_msg(args, out);
    }
    if (IS_CMD("/list")) {
        out->type = CMD_LIST;
        return PARSE_OK;
    }
    if (IS_CMD("/help")) {
        out->type = CMD_HELP;
        return PARSE_OK;
    }
    if (IS_CMD("/quit")) {
        out->type = CMD_QUIT;
        return PARSE_OK;
    }
#undef IS_CMD

    return PARSE_UNKNOWN_COMMAND;
}

const char *protocol_status_str(ParseStatus status)
{
    switch (status) {
    case PARSE_OK:
        return "OK";
    case PARSE_EMPTY:
        return "Empty message";
    case PARSE_TOO_LONG:
        return "Message too long";
    case PARSE_UNKNOWN_COMMAND:
        return "Unknown command, type /help";
    case PARSE_MISSING_ARGUMENT:
        return "Missing argument, type /help";
    case PARSE_INVALID_NAME:
        return "Names are 1-16 characters: letters, digits, _ or -";
    }
    return "Unknown error";
}
