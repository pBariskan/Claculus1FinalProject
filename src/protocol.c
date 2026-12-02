/*
 * protocol.c - Checking user input and turning it into a Command.
 * See protocol.h for the list of commands.
 */
#include "protocol.h"

#include <assert.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------
 * Small text helpers
 * ------------------------------------------------------------------ */

/* Return a pointer to the first character of text that is not a space. */
static const char *skip_spaces(const char *text)
{
    while (*text != '\0' && isspace((unsigned char)*text)) {
        text++;
    }
    return text;
}

/* Copy the first word of text into word_out (which has room for
 * word_size characters including '\0').
 * Returns a pointer to where the next word starts, or NULL if the word
 * was too long to fit (we report that instead of silently cutting it). */
static const char *read_word(const char *text, char *word_out, size_t word_size)
{
    text = skip_spaces(text);
    size_t length = 0;
    while (text[length] != '\0' && !isspace((unsigned char)text[length])) {
        length++;
    }
    if (length >= word_size) {
        return NULL;
    }
    memcpy(word_out, text, length);
    word_out[length] = '\0';
    return skip_spaces(text + length);
}

/* Copy text into text_out without the spaces at its end. */
static void copy_without_trailing_spaces(char *text_out, const char *text)
{
    size_t length = strlen(text);
    while (length > 0 && isspace((unsigned char)text[length - 1])) {
        length--;
    }
    memcpy(text_out, text, length);
    text_out[length] = '\0';
}

/* ---------------------------------------------------------------------
 * Validation
 * ------------------------------------------------------------------ */

bool is_valid_name(const char *name)
{
    if (name == NULL) {
        return false;
    }
    size_t length = strlen(name);
    if (length == 0 || length > MAX_NAME_LENGTH) {
        return false;
    }
    for (size_t i = 0; i < length; i++) {
        unsigned char c = (unsigned char)name[i];
        if (!isalnum(c) && c != '_' && c != '-') {
            return false;
        }
    }
    return true;
}

bool is_valid_filename(const char *filename)
{
    if (filename == NULL) {
        return false;
    }
    size_t length = strlen(filename);
    if (length == 0 || length > MAX_FILENAME_LENGTH || filename[0] == '.') {
        return false;
    }
    for (size_t i = 0; i < length; i++) {
        unsigned char c = (unsigned char)filename[i];
        if (!isalnum(c) && c != '.' && c != '_' && c != '-') {
            return false; /* this also rejects '/', so no folders */
        }
    }
    return true;
}

void remove_control_characters(char *text)
{
    for (; *text != '\0'; text++) {
        if (iscntrl((unsigned char)*text)) {
            *text = '?';
        }
    }
}

/* Turn "1234" into 1234. Only plain digits are accepted, and the value
 * must not be above MAX_FILE_SIZE. */
static bool parse_file_size(const char *text, size_t *size_out)
{
    if (*text == '\0' || strlen(text) > 9) { /* 9 digits is far above 10 MB */
        return false;
    }
    for (const char *c = text; *c != '\0'; c++) {
        if (!isdigit((unsigned char)*c)) {
            return false;
        }
    }
    unsigned long value = strtoul(text, NULL, 10);
    if (value > MAX_FILE_SIZE) {
        return false;
    }
    *size_out = (size_t)value;
    return true;
}

/* ---------------------------------------------------------------------
 * One function per command that takes arguments.
 * "arguments" is the rest of the line after the command word.
 * ------------------------------------------------------------------ */

/* /nick <name> */
static ParseResult parse_nick(const char *arguments, Command *command)
{
    if (*arguments == '\0') {
        return PARSE_MISSING_ARGUMENT;
    }
    const char *rest = read_word(arguments, command->target_name,
                                 sizeof command->target_name);
    if (rest == NULL || *rest != '\0' || !is_valid_name(command->target_name)) {
        return PARSE_INVALID_NAME; /* too long, two words, or bad characters */
    }
    command->type = CMD_NICK;
    return PARSE_OK;
}

/* /msg <name> <text> */
static ParseResult parse_msg(const char *arguments, Command *command)
{
    if (*arguments == '\0') {
        return PARSE_MISSING_ARGUMENT;
    }
    const char *message = read_word(arguments, command->target_name,
                                    sizeof command->target_name);
    if (message == NULL || !is_valid_name(command->target_name)) {
        return PARSE_INVALID_NAME;
    }
    if (*message == '\0') {
        return PARSE_MISSING_ARGUMENT; /* a name but no text */
    }
    copy_without_trailing_spaces(command->text, message);
    remove_control_characters(command->text);
    command->type = CMD_MSG;
    return PARSE_OK;
}

/* /file <name> <filename> <size> */
static ParseResult parse_file(const char *arguments, Command *command)
{
    char size_text[16];

    const char *rest = read_word(arguments, command->target_name,
                                 sizeof command->target_name);
    if (rest == NULL || !is_valid_name(command->target_name)) {
        return PARSE_INVALID_NAME;
    }
    rest = read_word(rest, command->filename, sizeof command->filename);
    if (rest == NULL || !is_valid_filename(command->filename)) {
        return PARSE_INVALID_FILENAME;
    }
    rest = read_word(rest, size_text, sizeof size_text);
    if (rest == NULL || *rest != '\0' || !parse_file_size(size_text, &command->file_size)) {
        return PARSE_INVALID_FILE_SIZE;
    }
    command->type = CMD_FILE;
    return PARSE_OK;
}

/* ---------------------------------------------------------------------
 * The main entry point
 * ------------------------------------------------------------------ */

ParseResult parse_command(const char *line, Command *command)
{
    /* A NULL here is a bug in our own code, not a user mistake, so we use
     * assert: it stops the program immediately during development. */
    assert(line != NULL && command != NULL);

    memset(command, 0, sizeof *command);

    if (strlen(line) > MAX_LINE_LENGTH) {
        return PARSE_LINE_TOO_LONG;
    }

    line = skip_spaces(line);
    if (*line == '\0') {
        return PARSE_EMPTY_LINE;
    }

    /* No '/' at the start: an ordinary message for everyone. */
    if (line[0] != '/') {
        copy_without_trailing_spaces(command->text, line);
        remove_control_characters(command->text);
        command->type = CMD_SAY;
        return PARSE_OK;
    }

    /* Otherwise split off the command word, e.g. "/msg". */
    char word[16];
    const char *arguments = read_word(line, word, sizeof word);
    if (arguments == NULL) {
        return PARSE_UNKNOWN_COMMAND; /* command word is absurdly long */
    }

    if (strcmp(word, "/nick") == 0) {
        return parse_nick(arguments, command);
    }
    if (strcmp(word, "/msg") == 0) {
        return parse_msg(arguments, command);
    }
    if (strcmp(word, "/file") == 0) {
        return parse_file(arguments, command);
    }
    if (strcmp(word, "/list") == 0) {
        command->type = CMD_LIST;
        return PARSE_OK;
    }
    if (strcmp(word, "/help") == 0) {
        command->type = CMD_HELP;
        return PARSE_OK;
    }
    if (strcmp(word, "/quit") == 0) {
        command->type = CMD_QUIT;
        return PARSE_OK;
    }
    return PARSE_UNKNOWN_COMMAND;
}

const char *parse_error_message(ParseResult result)
{
    switch (result) {
    case PARSE_OK:
        return "OK";
    case PARSE_EMPTY_LINE:
        return "Empty message";
    case PARSE_LINE_TOO_LONG:
        return "Message too long";
    case PARSE_UNKNOWN_COMMAND:
        return "Unknown command, type /help";
    case PARSE_MISSING_ARGUMENT:
        return "Missing argument, type /help";
    case PARSE_INVALID_NAME:
        return "Names are 1-16 characters: letters, digits, _ or -";
    case PARSE_INVALID_FILENAME:
        return "File names are 1-64 characters: letters, digits, . _ or -";
    case PARSE_INVALID_FILE_SIZE:
        return "Invalid file size (max 10 MB)";
    }
    return "Unknown error";
}
