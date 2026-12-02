// Unit tests for protocol.c: parsing and validating user input.
#include <gtest/gtest.h>

#include <string>

#include "protocol.h"

namespace {

Command parse_ok(const char *line)
{
    Command cmd;
    EXPECT_EQ(protocol_parse(line, &cmd), PARSE_OK) << "line: " << line;
    return cmd;
}

}  // namespace

TEST(Parse, PlainTextIsSay)
{
    Command cmd = parse_ok("hello world");
    EXPECT_EQ(cmd.type, CMD_SAY);
    EXPECT_STREQ(cmd.text, "hello world");
}

TEST(Parse, SurroundingWhitespaceIsTrimmed)
{
    Command cmd = parse_ok("   hi there \t\r");
    EXPECT_STREQ(cmd.text, "hi there");
}

TEST(Parse, EmptyAndBlankLines)
{
    Command cmd;
    EXPECT_EQ(protocol_parse("", &cmd), PARSE_EMPTY);
    EXPECT_EQ(protocol_parse("   \t ", &cmd), PARSE_EMPTY);
}

TEST(Parse, TooLongLineIsRejected)
{
    std::string line(CHAT_LINE_MAX + 1, 'a');
    Command cmd;
    EXPECT_EQ(protocol_parse(line.c_str(), &cmd), PARSE_TOO_LONG);
}

TEST(Parse, LineOfExactlyMaxLengthIsAccepted)
{
    std::string line(CHAT_LINE_MAX, 'a');
    Command cmd = parse_ok(line.c_str());
    EXPECT_EQ(std::string(cmd.text), line);
}

TEST(Parse, Nick)
{
    Command cmd = parse_ok("/nick alice");
    EXPECT_EQ(cmd.type, CMD_NICK);
    EXPECT_STREQ(cmd.target, "alice");
}

TEST(Parse, NickErrors)
{
    Command cmd;
    EXPECT_EQ(protocol_parse("/nick", &cmd), PARSE_MISSING_ARGUMENT);
    EXPECT_EQ(protocol_parse("/nick   ", &cmd), PARSE_MISSING_ARGUMENT);
    EXPECT_EQ(protocol_parse("/nick two words", &cmd), PARSE_INVALID_NAME);
    EXPECT_EQ(protocol_parse("/nick bad!name", &cmd), PARSE_INVALID_NAME);
    EXPECT_EQ(protocol_parse("/nick abcdefghijklmnopq", &cmd), PARSE_INVALID_NAME);  // 17 chars
}

TEST(Parse, PrivateMessage)
{
    Command cmd = parse_ok("/msg bob  see you at 5 ");
    EXPECT_EQ(cmd.type, CMD_MSG);
    EXPECT_STREQ(cmd.target, "bob");
    EXPECT_STREQ(cmd.text, "see you at 5");
}

TEST(Parse, PrivateMessageErrors)
{
    Command cmd;
    EXPECT_EQ(protocol_parse("/msg", &cmd), PARSE_MISSING_ARGUMENT);
    EXPECT_EQ(protocol_parse("/msg bob", &cmd), PARSE_MISSING_ARGUMENT);
    EXPECT_EQ(protocol_parse("/msg bob    ", &cmd), PARSE_MISSING_ARGUMENT);
    EXPECT_EQ(protocol_parse("/msg b@d hi", &cmd), PARSE_INVALID_NAME);
}

TEST(Parse, CommandsWithoutArguments)
{
    EXPECT_EQ(parse_ok("/list").type, CMD_LIST);
    EXPECT_EQ(parse_ok("/help").type, CMD_HELP);
    EXPECT_EQ(parse_ok("/quit").type, CMD_QUIT);
    EXPECT_EQ(parse_ok("  /quit  ").type, CMD_QUIT);
}

TEST(Parse, UnknownCommandsAndPrefixes)
{
    Command cmd;
    EXPECT_EQ(protocol_parse("/dance", &cmd), PARSE_UNKNOWN_COMMAND);
    EXPECT_EQ(protocol_parse("/", &cmd), PARSE_UNKNOWN_COMMAND);
    EXPECT_EQ(protocol_parse("/lis", &cmd), PARSE_UNKNOWN_COMMAND);    // prefix of /list
    EXPECT_EQ(protocol_parse("/listx", &cmd), PARSE_UNKNOWN_COMMAND);  // /list + extra
}

TEST(Parse, ControlCharactersAreSanitized)
{
    Command cmd = parse_ok("hi\x1b[31m red\x07");
    EXPECT_STREQ(cmd.text, "hi?[31m red?");
}

TEST(ValidName, AcceptsAndRejects)
{
    EXPECT_TRUE(protocol_valid_name("alice"));
    EXPECT_TRUE(protocol_valid_name("A_b-9"));
    EXPECT_TRUE(protocol_valid_name("abcdefghijklmnop"));  // exactly 16
    EXPECT_FALSE(protocol_valid_name(""));
    EXPECT_FALSE(protocol_valid_name(nullptr));
    EXPECT_FALSE(protocol_valid_name("abcdefghijklmnopq"));  // 17
    EXPECT_FALSE(protocol_valid_name("has space"));
    EXPECT_FALSE(protocol_valid_name("emoji\xF0\x9F\x98\x80"));
}

TEST(StatusStr, EveryStatusHasAMessage)
{
    for (int s = PARSE_OK; s <= PARSE_INVALID_NAME; s++) {
        EXPECT_STRNE(protocol_status_str(static_cast<ParseStatus>(s)), "Unknown error");
    }
}
