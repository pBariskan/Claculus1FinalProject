// Tests for protocol.c: checking user input and turning it into a Command.
#include <gtest/gtest.h>

#include <string>

#include "protocol.h"

namespace {

// Parse a line that must be valid, and return the Command.
Command parse_valid(const char *line)
{
    Command command;
    EXPECT_EQ(parse_command(line, &command), PARSE_OK) << "line: " << line;
    return command;
}

ParseResult parse(const char *line)
{
    Command command;
    return parse_command(line, &command);
}

}  // namespace

// ---- plain messages -------------------------------------------------

TEST(ParseMessage, PlainTextIsSentToEveryone)
{
    Command command = parse_valid("hello world");
    EXPECT_EQ(command.type, CMD_SAY);
    EXPECT_STREQ(command.text, "hello world");
}

TEST(ParseMessage, SpacesAroundTheTextAreRemoved)
{
    EXPECT_STREQ(parse_valid("   hi there \t\r").text, "hi there");
}

TEST(ParseMessage, EmptyLinesAreIgnored)
{
    EXPECT_EQ(parse(""), PARSE_EMPTY_LINE);
    EXPECT_EQ(parse("   \t "), PARSE_EMPTY_LINE);
}

TEST(ParseMessage, LengthLimit)
{
    std::string longest(MAX_LINE_LENGTH, 'a');
    std::string too_long(MAX_LINE_LENGTH + 1, 'a');
    EXPECT_EQ(std::string(parse_valid(longest.c_str()).text), longest);
    EXPECT_EQ(parse(too_long.c_str()), PARSE_LINE_TOO_LONG);
}

TEST(ParseMessage, ControlCharactersAreReplaced)
{
    // \x1b starts a terminal color code, \x07 rings the bell.
    EXPECT_STREQ(parse_valid("hi\x1b[31m red\x07").text, "hi?[31m red?");
}

// ---- commands -------------------------------------------------------

TEST(ParseCommand, Nick)
{
    Command command = parse_valid("/nick alice");
    EXPECT_EQ(command.type, CMD_NICK);
    EXPECT_STREQ(command.target_name, "alice");
}

TEST(ParseCommand, NickMistakes)
{
    EXPECT_EQ(parse("/nick"), PARSE_MISSING_ARGUMENT);
    EXPECT_EQ(parse("/nick   "), PARSE_MISSING_ARGUMENT);
    EXPECT_EQ(parse("/nick two words"), PARSE_INVALID_NAME);
    EXPECT_EQ(parse("/nick bad!name"), PARSE_INVALID_NAME);
    EXPECT_EQ(parse("/nick abcdefghijklmnopq"), PARSE_INVALID_NAME);  // 17 characters
}

TEST(ParseCommand, PrivateMessage)
{
    Command command = parse_valid("/msg bob  see you at 5 ");
    EXPECT_EQ(command.type, CMD_MSG);
    EXPECT_STREQ(command.target_name, "bob");
    EXPECT_STREQ(command.text, "see you at 5");
}

TEST(ParseCommand, PrivateMessageMistakes)
{
    EXPECT_EQ(parse("/msg"), PARSE_MISSING_ARGUMENT);
    EXPECT_EQ(parse("/msg bob"), PARSE_MISSING_ARGUMENT);
    EXPECT_EQ(parse("/msg bob    "), PARSE_MISSING_ARGUMENT);
    EXPECT_EQ(parse("/msg b@d hi"), PARSE_INVALID_NAME);
}

TEST(ParseCommand, CommandsWithoutArguments)
{
    EXPECT_EQ(parse_valid("/list").type, CMD_LIST);
    EXPECT_EQ(parse_valid("/help").type, CMD_HELP);
    EXPECT_EQ(parse_valid("/quit").type, CMD_QUIT);
    EXPECT_EQ(parse_valid("  /quit  ").type, CMD_QUIT);
}

TEST(ParseCommand, UnknownCommands)
{
    EXPECT_EQ(parse("/dance"), PARSE_UNKNOWN_COMMAND);
    EXPECT_EQ(parse("/"), PARSE_UNKNOWN_COMMAND);
    EXPECT_EQ(parse("/lis"), PARSE_UNKNOWN_COMMAND);    // start of /list
    EXPECT_EQ(parse("/listx"), PARSE_UNKNOWN_COMMAND);  // /list plus more
    EXPECT_EQ(parse("/averyveryverylongcommandword"), PARSE_UNKNOWN_COMMAND);
}

// ---- file header ----------------------------------------------------

TEST(ParseFile, ValidHeader)
{
    Command command = parse_valid("/file bob notes.pdf 1234");
    EXPECT_EQ(command.type, CMD_FILE);
    EXPECT_STREQ(command.target_name, "bob");
    EXPECT_STREQ(command.filename, "notes.pdf");
    EXPECT_EQ(command.file_size, 1234u);
}

TEST(ParseFile, EmptyFileIsAllowed)
{
    EXPECT_EQ(parse_valid("/file bob empty.txt 0").file_size, 0u);
}

TEST(ParseFile, SizeLimit)
{
    std::string largest = "/file bob a.bin " + std::to_string(MAX_FILE_SIZE);
    std::string too_large = "/file bob a.bin " + std::to_string(MAX_FILE_SIZE + 1);
    EXPECT_EQ(parse_valid(largest.c_str()).file_size, static_cast<size_t>(MAX_FILE_SIZE));
    EXPECT_EQ(parse(too_large.c_str()), PARSE_INVALID_FILE_SIZE);
}

TEST(ParseFile, Mistakes)
{
    EXPECT_EQ(parse("/file"), PARSE_INVALID_NAME);
    EXPECT_EQ(parse("/file bob"), PARSE_INVALID_FILENAME);
    EXPECT_EQ(parse("/file bob notes.pdf"), PARSE_INVALID_FILE_SIZE);
    EXPECT_EQ(parse("/file bob notes.pdf -5"), PARSE_INVALID_FILE_SIZE);
    EXPECT_EQ(parse("/file bob notes.pdf 12abc"), PARSE_INVALID_FILE_SIZE);
    EXPECT_EQ(parse("/file bob notes.pdf 12 extra"), PARSE_INVALID_FILE_SIZE);
    EXPECT_EQ(parse("/file bob ../secret 12"), PARSE_INVALID_FILENAME);
}

// ---- validation helpers --------------------------------------------

TEST(Validation, Names)
{
    EXPECT_TRUE(is_valid_name("alice"));
    EXPECT_TRUE(is_valid_name("A_b-9"));
    EXPECT_TRUE(is_valid_name("abcdefghijklmnop"));  // exactly 16
    EXPECT_FALSE(is_valid_name(""));
    EXPECT_FALSE(is_valid_name(nullptr));
    EXPECT_FALSE(is_valid_name("abcdefghijklmnopq"));  // 17
    EXPECT_FALSE(is_valid_name("has space"));
    EXPECT_FALSE(is_valid_name("emoji\xF0\x9F\x98\x80"));
}

TEST(Validation, FileNames)
{
    EXPECT_TRUE(is_valid_filename("notes.pdf"));
    EXPECT_TRUE(is_valid_filename("report_v2-final.tar.gz"));
    EXPECT_FALSE(is_valid_filename(""));
    EXPECT_FALSE(is_valid_filename(nullptr));
    EXPECT_FALSE(is_valid_filename(".hidden"));        // starts with '.'
    EXPECT_FALSE(is_valid_filename(".."));             // parent folder
    EXPECT_FALSE(is_valid_filename("dir/file.txt"));   // contains a folder
    EXPECT_FALSE(is_valid_filename("my file.txt"));    // space
    EXPECT_FALSE(is_valid_filename(std::string(MAX_FILENAME_LENGTH + 1, 'a').c_str()));
}

TEST(Validation, EveryParseResultHasAMessage)
{
    for (int r = PARSE_OK; r <= PARSE_INVALID_FILE_SIZE; r++) {
        EXPECT_STRNE(parse_error_message(static_cast<ParseResult>(r)), "Unknown error");
    }
}
