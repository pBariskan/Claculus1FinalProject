// Tests for client_list.c. A socketpair() is two sockets already connected
// to each other: we give one end to the list and read the other end to
// see what the list sent.
#include <gtest/gtest.h>

#include <sys/socket.h>
#include <unistd.h>

#include <string>
#include <thread>
#include <vector>

#include "client_list.h"

namespace {

class ClientListTest : public ::testing::Test {
protected:
    void SetUp() override { client_list_init(&list); }

    void TearDown() override
    {
        client_list_destroy(&list);
        for (int s : open_sockets) {
            close(s);
        }
    }

    // Returns {end given to the list, end the test reads}.
    std::pair<int, int> make_connection()
    {
        int ends[2];
        EXPECT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, ends), 0);
        open_sockets.push_back(ends[0]);
        open_sockets.push_back(ends[1]);
        return {ends[0], ends[1]};
    }

    // Everything that is waiting on the socket right now (does not wait).
    static std::string received(int s)
    {
        char buffer[1024];
        ssize_t n = recv(s, buffer, sizeof buffer, MSG_DONTWAIT);
        return n > 0 ? std::string(buffer, static_cast<size_t>(n)) : std::string();
    }

    std::string name_of(int id)
    {
        char name[MAX_NAME_LENGTH + 1];
        EXPECT_TRUE(client_list_get_name(&list, id, name, sizeof name));
        return name;
    }

    ClientList list;
    std::vector<int> open_sockets;
};

}  // namespace

TEST_F(ClientListTest, NewUsersGetGuestNames)
{
    int a = client_list_add(&list, 100);
    int b = client_list_add(&list, 101);
    EXPECT_EQ(name_of(a), "guest0");
    EXPECT_EQ(name_of(b), "guest1");
    EXPECT_EQ(client_list_count(&list), 2u);
}

TEST_F(ClientListTest, FullServerRefusesNewUsers)
{
    for (int i = 0; i < MAX_CLIENTS; i++) {
        ASSERT_EQ(client_list_add(&list, 100 + i), i);
    }
    EXPECT_EQ(client_list_add(&list, 999), -1);
}

TEST_F(ClientListTest, FreedSlotIsReused)
{
    client_list_add(&list, 100);
    int b = client_list_add(&list, 101);
    client_list_remove(&list, b);
    EXPECT_EQ(client_list_count(&list), 1u);
    EXPECT_EQ(client_list_add(&list, 102), b);
}

TEST_F(ClientListTest, NamesAreUniqueIgnoringCase)
{
    int a = client_list_add(&list, 100);
    int b = client_list_add(&list, 101);
    EXPECT_EQ(client_list_rename(&list, a, "Alice"), RENAME_OK);
    EXPECT_EQ(client_list_rename(&list, b, "alice"), RENAME_NAME_TAKEN);
    EXPECT_EQ(client_list_rename(&list, a, "ALICE"), RENAME_OK);  // own name: fine
    EXPECT_EQ(name_of(a), "ALICE");
}

TEST_F(ClientListTest, GuestNameAvoidsNamesAlreadyTaken)
{
    int a = client_list_add(&list, 100);
    ASSERT_EQ(client_list_rename(&list, a, "guest1"), RENAME_OK);
    int b = client_list_add(&list, 101);  // slot 1 would normally be "guest1"
    EXPECT_NE(name_of(b), "guest1");
}

TEST_F(ClientListTest, InvalidIdsAreHandled)
{
    char name[MAX_NAME_LENGTH + 1];
    EXPECT_FALSE(client_list_get_name(&list, -1, name, sizeof name));
    EXPECT_FALSE(client_list_get_name(&list, MAX_CLIENTS, name, sizeof name));
    EXPECT_FALSE(client_list_get_name(&list, 3, name, sizeof name));  // free slot
    EXPECT_EQ(client_list_rename(&list, 3, "bob"), RENAME_INVALID);
    client_list_remove(&list, -5);  // must not crash
}

TEST_F(ClientListTest, AllNames)
{
    client_list_rename(&list, client_list_add(&list, 100), "alice");
    client_list_rename(&list, client_list_add(&list, 101), "bob");
    char names[64];
    client_list_all_names(&list, names, sizeof names);
    EXPECT_STREQ(names, "alice, bob");
}

TEST_F(ClientListTest, AllNamesNeverCutsANameInHalf)
{
    client_list_add(&list, 100);
    client_list_add(&list, 101);
    char names[10];
    client_list_all_names(&list, names, sizeof names);
    EXPECT_STREQ(names, "guest0");  // "guest0, guest1" does not fit
}

TEST_F(ClientListTest, SendToAllSkipsTheSender)
{
    auto [alice_socket, alice_reads] = make_connection();
    auto [bob_socket, bob_reads] = make_connection();
    int alice = client_list_add(&list, alice_socket);
    client_list_add(&list, bob_socket);

    client_list_send_to_all(&list, alice, "hello");
    EXPECT_EQ(received(alice_reads), "");
    EXPECT_EQ(received(bob_reads), "hello\n");
}

TEST_F(ClientListTest, SendToOneReachesOnlyThatUser)
{
    auto [alice_socket, alice_reads] = make_connection();
    auto [bob_socket, bob_reads] = make_connection();
    client_list_add(&list, alice_socket);
    client_list_rename(&list, client_list_add(&list, bob_socket), "bob");

    EXPECT_TRUE(client_list_send_to_one(&list, "BOB", "psst"));
    EXPECT_FALSE(client_list_send_to_one(&list, "nobody", "psst"));
    EXPECT_EQ(received(alice_reads), "");
    EXPECT_EQ(received(bob_reads), "psst\n");
}

TEST_F(ClientListTest, SendFileSendsHeaderThenBytes)
{
    auto [bob_socket, bob_reads] = make_connection();
    client_list_rename(&list, client_list_add(&list, bob_socket), "bob");

    const char data[] = {'a', '\n', '\0', 'b'};  // any bytes, even '\0' and '\n'
    EXPECT_TRUE(client_list_send_file(&list, "bob", "alice", "x.bin", data, sizeof data));
    EXPECT_EQ(received(bob_reads), std::string("/file alice x.bin 4\n") + std::string(data, 4));
    EXPECT_FALSE(client_list_send_file(&list, "nobody", "alice", "x.bin", data, sizeof data));
}

// Many threads adding and removing users at once must never lose or
// double-count a slot. Without the mutex this test fails or crashes.
TEST_F(ClientListTest, ManyThreadsAtOnce)
{
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; t++) {
        threads.emplace_back([this] {
            for (int round = 0; round < 2000; round++) {
                int id = client_list_add(&list, 100);
                if (id != -1) {
                    client_list_remove(&list, id);
                }
            }
        });
    }
    for (auto &thread : threads) {
        thread.join();
    }
    EXPECT_EQ(client_list_count(&list), 0u);
}
