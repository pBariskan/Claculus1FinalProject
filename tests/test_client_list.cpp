// Unit tests for client_list.c. Real socket pairs stand in for network
// connections, so broadcasts can be checked by reading the other end.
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
    void SetUp() override { cl_init(&list); }

    void TearDown() override
    {
        cl_destroy(&list);
        for (int fd : fds) {
            close(fd);
        }
    }

    // Returns {server end, test end} of a connected socket pair.
    std::pair<int, int> make_pair()
    {
        int sv[2];
        EXPECT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);
        fds.push_back(sv[0]);
        fds.push_back(sv[1]);
        return {sv[0], sv[1]};
    }

    // Reads whatever is waiting on fd (non-blocking peek after a send).
    static std::string drain(int fd)
    {
        char buf[1024];
        ssize_t n = recv(fd, buf, sizeof buf, MSG_DONTWAIT);
        return n > 0 ? std::string(buf, static_cast<size_t>(n)) : std::string();
    }

    std::string name_of(int id)
    {
        char name[CHAT_NAME_MAX + 1];
        EXPECT_TRUE(cl_get_name(&list, id, name, sizeof name));
        return name;
    }

    ClientList list;
    std::vector<int> fds;
};

}  // namespace

TEST_F(ClientListTest, AddGivesGuestNames)
{
    int a = cl_add(&list, 100);
    int b = cl_add(&list, 101);
    EXPECT_EQ(a, 0);
    EXPECT_EQ(b, 1);
    EXPECT_EQ(name_of(a), "guest0");
    EXPECT_EQ(name_of(b), "guest1");
    EXPECT_EQ(cl_count(&list), 2u);
}

TEST_F(ClientListTest, FullListRefusesNewClients)
{
    for (int i = 0; i < CHAT_MAX_CLIENTS; i++) {
        ASSERT_EQ(cl_add(&list, 100 + i), i);
    }
    EXPECT_EQ(cl_add(&list, 999), -1);
}

TEST_F(ClientListTest, RemovedSlotIsReused)
{
    cl_add(&list, 100);
    int b = cl_add(&list, 101);
    cl_remove(&list, b);
    EXPECT_EQ(cl_count(&list), 1u);
    EXPECT_EQ(cl_add(&list, 102), b);
}

TEST_F(ClientListTest, RenameRejectsDuplicatesCaseInsensitively)
{
    int a = cl_add(&list, 100);
    int b = cl_add(&list, 101);
    EXPECT_EQ(cl_rename(&list, a, "Alice"), CL_OK);
    EXPECT_EQ(cl_rename(&list, b, "alice"), CL_NAME_TAKEN);
    EXPECT_EQ(cl_rename(&list, a, "ALICE"), CL_OK);  // renaming yourself is fine
    EXPECT_EQ(name_of(a), "ALICE");
}

TEST_F(ClientListTest, GuestNameSkipsNamesAlreadyTaken)
{
    int a = cl_add(&list, 100);
    ASSERT_EQ(cl_rename(&list, a, "guest1"), CL_OK);
    int b = cl_add(&list, 101);  // slot 1 would be "guest1"
    EXPECT_NE(name_of(b), "guest1");
}

TEST_F(ClientListTest, InvalidIdsAreHandled)
{
    char name[CHAT_NAME_MAX + 1];
    EXPECT_FALSE(cl_get_name(&list, -1, name, sizeof name));
    EXPECT_FALSE(cl_get_name(&list, CHAT_MAX_CLIENTS, name, sizeof name));
    EXPECT_FALSE(cl_get_name(&list, 3, name, sizeof name));  // unused slot
    EXPECT_EQ(cl_rename(&list, 3, "bob"), CL_INVALID);
    cl_remove(&list, -5);  // must not crash
}

TEST_F(ClientListTest, NamesListsEveryone)
{
    int a = cl_add(&list, 100);
    int b = cl_add(&list, 101);
    cl_rename(&list, a, "alice");
    cl_rename(&list, b, "bob");
    char out[64];
    cl_names(&list, out, sizeof out);
    EXPECT_STREQ(out, "alice, bob");
}

TEST_F(ClientListTest, NamesTruncatesSafely)
{
    cl_add(&list, 100);
    cl_add(&list, 101);
    char out[10];
    cl_names(&list, out, sizeof out);
    EXPECT_STREQ(out, "guest0");  // "guest0, guest1" does not fit
}

TEST_F(ClientListTest, BroadcastSkipsSender)
{
    auto [s1, t1] = make_pair();
    auto [s2, t2] = make_pair();
    int a = cl_add(&list, s1);
    cl_add(&list, s2);

    cl_broadcast(&list, a, "hello");
    EXPECT_EQ(drain(t1), "");
    EXPECT_EQ(drain(t2), "hello\n");
}

TEST_F(ClientListTest, SendToNameReachesOnlyThatClient)
{
    auto [s1, t1] = make_pair();
    auto [s2, t2] = make_pair();
    cl_add(&list, s1);
    int b = cl_add(&list, s2);
    cl_rename(&list, b, "bob");

    EXPECT_TRUE(cl_send_to_name(&list, "BOB", "psst"));
    EXPECT_FALSE(cl_send_to_name(&list, "nobody", "psst"));
    EXPECT_EQ(drain(t1), "");
    EXPECT_EQ(drain(t2), "psst\n");
}

// Many threads adding and removing at once must never lose or duplicate
// a slot. Without the mutex this test fails or crashes intermittently.
TEST_F(ClientListTest, ConcurrentAddRemoveKeepsCountConsistent)
{
    constexpr int kThreads = 8;
    constexpr int kRounds = 2000;
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; t++) {
        threads.emplace_back([this] {
            for (int r = 0; r < kRounds; r++) {
                int id = cl_add(&list, 100);
                if (id >= 0) {
                    cl_remove(&list, id);
                }
            }
        });
    }
    for (auto &th : threads) {
        th.join();
    }
    EXPECT_EQ(cl_count(&list), 0u);
}
