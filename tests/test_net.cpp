// Unit tests for net.c: port parsing and turning a byte stream into lines.
#include <gtest/gtest.h>

#include <sys/socket.h>
#include <unistd.h>

#include <string>

#include "net.h"

TEST(ParsePort, ValidAndInvalid)
{
    uint16_t port = 0;
    EXPECT_TRUE(net_parse_port("5555", &port));
    EXPECT_EQ(port, 5555);
    EXPECT_TRUE(net_parse_port("1", &port));
    EXPECT_TRUE(net_parse_port("65535", &port));
    EXPECT_FALSE(net_parse_port("0", &port));
    EXPECT_FALSE(net_parse_port("65536", &port));
    EXPECT_FALSE(net_parse_port("-1", &port));
    EXPECT_FALSE(net_parse_port("80x", &port));
    EXPECT_FALSE(net_parse_port("", &port));
    EXPECT_FALSE(net_parse_port(nullptr, &port));
    EXPECT_FALSE(net_parse_port("99999999999999999999", &port));
}

namespace {

class LineReaderTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);
        lr_init(&reader);
    }
    void TearDown() override
    {
        close(sv[0]);
        if (sv[1] >= 0) {
            close(sv[1]);
        }
    }

    void write_raw(const std::string &bytes)
    {
        ASSERT_EQ(net_send_all(sv[1], bytes.data(), bytes.size()), 0);
    }

    LrStatus next(std::string &line)
    {
        char out[CHAT_LINE_MAX + 1];
        LrStatus s = lr_read_line(&reader, sv[0], out, sizeof out);
        line = (s == LR_LINE) ? out : "";
        return s;
    }

    int sv[2];
    LineReader reader;
};

}  // namespace

TEST_F(LineReaderTest, TwoLinesInOneWrite)
{
    write_raw("first\nsecond\n");
    std::string line;
    ASSERT_EQ(next(line), LR_LINE);
    EXPECT_EQ(line, "first");
    ASSERT_EQ(next(line), LR_LINE);
    EXPECT_EQ(line, "second");
}

TEST_F(LineReaderTest, OneLineSplitAcrossWrites)
{
    write_raw("hel");
    write_raw("lo\n");
    std::string line;
    ASSERT_EQ(next(line), LR_LINE);
    EXPECT_EQ(line, "hello");
}

TEST_F(LineReaderTest, CrLfIsStripped)
{
    write_raw("windows\r\n");
    std::string line;
    ASSERT_EQ(next(line), LR_LINE);
    EXPECT_EQ(line, "windows");
}

TEST_F(LineReaderTest, EmptyLine)
{
    write_raw("\n");
    std::string line = "x";
    ASSERT_EQ(next(line), LR_LINE);
    EXPECT_EQ(line, "");
}

TEST_F(LineReaderTest, MaxLengthLineFits)
{
    std::string max(CHAT_LINE_MAX, 'm');
    write_raw(max + "\r\n");
    std::string line;
    ASSERT_EQ(next(line), LR_LINE);
    EXPECT_EQ(line, max);
}

TEST_F(LineReaderTest, OverlongLineIsDroppedAndNextLineSurvives)
{
    write_raw(std::string(CHAT_LINE_MAX * 3, 'x') + "\nok\n");
    std::string line;
    EXPECT_EQ(next(line), LR_TOO_LONG);
    ASSERT_EQ(next(line), LR_LINE);
    EXPECT_EQ(line, "ok");
}

TEST_F(LineReaderTest, OneByteOverIsTooLong)
{
    write_raw(std::string(CHAT_LINE_MAX + 1, 'y') + "\nok\n");
    std::string line;
    EXPECT_EQ(next(line), LR_TOO_LONG);
    ASSERT_EQ(next(line), LR_LINE);
    EXPECT_EQ(line, "ok");
}

TEST_F(LineReaderTest, PeerCloseIsEof)
{
    write_raw("last\n");
    close(sv[1]);
    sv[1] = -1;
    std::string line;
    ASSERT_EQ(next(line), LR_LINE);
    EXPECT_EQ(next(line), LR_EOF);
}
