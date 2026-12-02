// Tests for net.c: port parsing and rebuilding lines from a byte stream.
#include <gtest/gtest.h>

#include <sys/socket.h>
#include <unistd.h>

#include <string>
#include <thread>
#include <vector>

#include "net.h"

TEST(ParsePort, ValidAndInvalid)
{
    uint16_t port = 0;
    EXPECT_TRUE(parse_port("5555", &port));
    EXPECT_EQ(port, 5555);
    EXPECT_TRUE(parse_port("1", &port));
    EXPECT_TRUE(parse_port("65535", &port));
    EXPECT_FALSE(parse_port("0", &port));
    EXPECT_FALSE(parse_port("65536", &port));
    EXPECT_FALSE(parse_port("-1", &port));
    EXPECT_FALSE(parse_port("80x", &port));
    EXPECT_FALSE(parse_port("", &port));
    EXPECT_FALSE(parse_port(nullptr, &port));
    EXPECT_FALSE(parse_port("99999999999999999999", &port));
}

namespace {

// writer_end plays the other program; the LineReader reads reader_end.
class LineReaderTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        int ends[2];
        ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, ends), 0);
        reader_end = ends[0];
        writer_end = ends[1];
        line_reader_init(&reader);
    }
    void TearDown() override
    {
        close(reader_end);
        if (writer_end >= 0) {
            close(writer_end);
        }
    }

    void write_raw(const std::string &bytes)
    {
        ASSERT_TRUE(send_all_bytes(writer_end, bytes.data(), bytes.size()));
    }

    ReadResult next_line(std::string &line)
    {
        char buffer[MAX_LINE_LENGTH + 1];
        ReadResult result = read_line(&reader, reader_end, buffer);
        line = (result == READ_OK) ? buffer : "";
        return result;
    }

    int reader_end = -1;
    int writer_end = -1;
    LineReader reader;
};

}  // namespace

TEST_F(LineReaderTest, TwoLinesArrivingTogether)
{
    write_raw("first\nsecond\n");
    std::string line;
    ASSERT_EQ(next_line(line), READ_OK);
    EXPECT_EQ(line, "first");
    ASSERT_EQ(next_line(line), READ_OK);
    EXPECT_EQ(line, "second");
}

TEST_F(LineReaderTest, OneLineArrivingInPieces)
{
    write_raw("hel");
    write_raw("lo\n");
    std::string line;
    ASSERT_EQ(next_line(line), READ_OK);
    EXPECT_EQ(line, "hello");
}

TEST_F(LineReaderTest, WindowsLineEnding)
{
    write_raw("windows\r\n");
    std::string line;
    ASSERT_EQ(next_line(line), READ_OK);
    EXPECT_EQ(line, "windows");
}

TEST_F(LineReaderTest, EmptyLine)
{
    write_raw("\n");
    std::string line = "x";
    ASSERT_EQ(next_line(line), READ_OK);
    EXPECT_EQ(line, "");
}

TEST_F(LineReaderTest, LongestAllowedLine)
{
    std::string longest(MAX_LINE_LENGTH, 'm');
    write_raw(longest + "\r\n");
    std::string line;
    ASSERT_EQ(next_line(line), READ_OK);
    EXPECT_EQ(line, longest);
}

TEST_F(LineReaderTest, TooLongLineIsSkippedAndNextLineSurvives)
{
    write_raw(std::string(MAX_LINE_LENGTH * 3, 'x') + "\nok\n");
    std::string line;
    EXPECT_EQ(next_line(line), READ_TOO_LONG);
    ASSERT_EQ(next_line(line), READ_OK);
    EXPECT_EQ(line, "ok");
}

TEST_F(LineReaderTest, OneCharacterTooLong)
{
    write_raw(std::string(MAX_LINE_LENGTH + 1, 'y') + "\nok\n");
    std::string line;
    EXPECT_EQ(next_line(line), READ_TOO_LONG);
    ASSERT_EQ(next_line(line), READ_OK);
    EXPECT_EQ(line, "ok");
}

TEST_F(LineReaderTest, ClosedConnection)
{
    write_raw("last\n");
    close(writer_end);
    writer_end = -1;
    std::string line;
    ASSERT_EQ(next_line(line), READ_OK);
    EXPECT_EQ(next_line(line), READ_CLOSED);
}

// A file arrives as a header line followed directly by raw bytes, often in
// the same packet. read_bytes must use what read_line already buffered.
TEST_F(LineReaderTest, LineThenFileBytesThenLine)
{
    std::string file = std::string("bin\n\0ary", 8);
    write_raw("/file bob x.bin 8\n" + file + "after\n");

    std::string line;
    ASSERT_EQ(next_line(line), READ_OK);
    EXPECT_EQ(line, "/file bob x.bin 8");

    std::vector<char> data(8);
    ASSERT_EQ(read_bytes(&reader, reader_end, data.data(), data.size()), READ_OK);
    EXPECT_EQ(std::string(data.data(), data.size()), file);

    ASSERT_EQ(next_line(line), READ_OK);
    EXPECT_EQ(line, "after");
}

TEST_F(LineReaderTest, LargeFileBiggerThanTheLineBuffer)
{
    std::string file(100000, 'z');
    std::thread writer([&] { write_raw(file); });  // too big to write before reading
    std::vector<char> data(file.size());
    EXPECT_EQ(read_bytes(&reader, reader_end, data.data(), data.size()), READ_OK);
    writer.join();
    EXPECT_EQ(std::string(data.data(), data.size()), file);
}

TEST_F(LineReaderTest, ConnectionClosedInTheMiddleOfAFile)
{
    write_raw("abc");
    close(writer_end);
    writer_end = -1;
    std::vector<char> data(10);
    EXPECT_EQ(read_bytes(&reader, reader_end, data.data(), data.size()), READ_CLOSED);
}
