//==========================================================================
// ObTools::Tube: test-tube.cc
//
// Test harness for Tube functions
//
// Copyright (c) 2011 Paul Clark.  All rights reserved
// This code comes with NO WARRANTY and is subject to licence agreement
//==========================================================================

#include <gtest/gtest.h>
#include "ot-tube.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <csignal>
#include <thread>
#include <vector>

using namespace std;
using namespace ObTools;

TEST(TagTests, TestTagRoundTrip)
{
  Tube::tag_t ABCD_tag = Tube::string_to_tag("ABCD");
  ASSERT_EQ(ABCD_tag, 0x41424344);

  string ABCD_recovered_tag = Tube::tag_to_string(ABCD_tag);
  ASSERT_EQ(ABCD_recovered_tag, "ABCD");
}

namespace {

//--------------------------------------------------------------------------
// Minimal raw TCP server on an ephemeral loopback port, keeping every
// connection it accepts - so the test controls exactly what each of the
// client's sockets sees, without depending on Tube::Server
class RawServer
{
  int listen_fd{-1};
  MT::Mutex mutex;
  vector<int> conns;
  thread accepter;

 public:
  int port{0};

  RawServer()
  {
    listen_fd = ::socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    ::setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    ::bind(listen_fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
    socklen_t len = sizeof(addr);
    ::getsockname(listen_fd, reinterpret_cast<sockaddr *>(&addr), &len);
    port = ntohs(addr.sin_port);
    ::listen(listen_fd, 5);
    accepter = thread([this]()
    {
      for (;;)
      {
        int fd = ::accept(listen_fd, nullptr, nullptr);
        if (fd < 0) return;
        MT::Lock lock(mutex);
        conns.push_back(fd);
      }
    });
  }

  int count() { MT::Lock lock(mutex); return conns.size(); }
  int latest() { MT::Lock lock(mutex); return conns.empty()?-1:conns.back(); }

  // Wait for at least n connections, up to timeout
  bool wait_for(int n, int timeout_ms)
  {
    for (int i=0; i<timeout_ms/10; i++)
    {
      if (count() >= n) return true;
      this_thread::sleep_for(chrono::milliseconds{10});
    }
    return false;
  }

  // Drop the latest connection, as a restarting server would - closed,
  // so the client's writes to it fail
  void drop_latest()
  {
    MT::Lock lock(mutex);
    ::close(conns.back());
    conns.back() = -1;
  }

  // Send a Tube message on the given connection
  bool send_message(int fd, Tube::tag_t tag, const string& data)
  {
    uint32_t header[3] = { htonl(tag), htonl(data.size()), htonl(0) };
    if (::write(fd, header, sizeof(header)) != (ssize_t)sizeof(header))
      return false;
    return ::write(fd, data.data(), data.size()) == (ssize_t)data.size();
  }

  // Read a Tube message from the given connection, with timeout
  bool read_message(int fd, Tube::tag_t& tag, string& data, int timeout_ms)
  {
    timeval tv{timeout_ms/1000, (timeout_ms%1000)*1000};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    uint32_t header[3];
    if (::recv(fd, header, sizeof(header), MSG_WAITALL)
        != (ssize_t)sizeof(header)) return false;
    tag = ntohl(header[0]);
    data.resize(ntohl(header[1]));
    if (data.empty()) return true;
    return ::recv(fd, &data[0], data.size(), MSG_WAITALL)
      == (ssize_t)data.size();
  }

  ~RawServer()
  {
    ::shutdown(listen_fd, SHUT_RDWR);
    ::close(listen_fd);
    accepter.join();
    MT::Lock lock(mutex);
    for (auto fd: conns) if (fd >= 0) ::close(fd);
  }
};

// Wait for a valid message from the client, skipping the empty ones it
// posts on restart
bool client_receive(Tube::Client& client, Tube::Message& msg, int timeout_ms)
{
  for (int i=0; i<timeout_ms/10; i++)
  {
    while (client.poll())
      if (client.wait(msg)) return true;
    this_thread::sleep_for(chrono::milliseconds{10});
  }
  return false;
}

} // anon

// When the server drops the connection while the client has messages to
// send, both the client's send and receive threads see the socket fail.
// Only one connection must replace it, and the receive thread must read
// from whichever socket is current - not stay blocked on one the send
// thread restarted from under it (the ps-reporterd hang after ot-xmlmesh
// restarts)
TEST(ClientTests, TestRecoversWhenSendAndReceiveBothSeeSocketFail)
{
  signal(SIGPIPE, SIG_IGN);
  RawServer server;
  Net::EndPoint ep(Net::IPAddress("127.0.0.1"), server.port);
  // Deleted only if the test passes: a client whose receive thread is stuck
  // on an orphaned socket would hang its destructor
  auto client = new Tube::Client(ep, "TestClient");
  client->start();
  ASSERT_TRUE(server.wait_for(1, 2000));

  // Server goes away - the receive thread sees EOF at once and restarts
  // after a second
  server.drop_latest();

  // ... and the send thread fails a little later, writing into the dead
  // socket
  this_thread::sleep_for(chrono::milliseconds{200});
  for (int i=0; i<3; i++)
  {
    Tube::Message msg(Tube::string_to_tag("LOST"), "lost");
    client->send(msg);
    this_thread::sleep_for(chrono::milliseconds{50});
  }

  // Let both threads' restart delays pass
  this_thread::sleep_for(chrono::milliseconds{3000});
  ASSERT_GE(server.count(), 2);

  // Server sends on the client's current connection - client must get it
  int fd = server.latest();
  ASSERT_TRUE(server.send_message(fd, Tube::string_to_tag("PING"), "hello"));
  Tube::Message received;
  ASSERT_TRUE(client_receive(*client, received, 3000))
    << "client never read from its current socket ("
    << server.count() << " connections accepted)";
  EXPECT_EQ("PING", Tube::tag_to_string(received.tag));
  EXPECT_EQ("hello", received.data);

  // And the client's sends arrive on the same connection
  Tube::Message reply(Tube::string_to_tag("PONG"), "world");
  client->send(reply);
  Tube::tag_t tag = 0;
  string data;
  ASSERT_TRUE(server.read_message(fd, tag, data, 3000));

  // The LOST message that hit the dead socket is dropped, but ones queued
  // behind it while the send thread waited for the restart go out on the
  // new connection first
  for (int i=0; i<3 && Tube::tag_to_string(tag) == "LOST"; i++)
    ASSERT_TRUE(server.read_message(fd, tag, data, 3000));
  EXPECT_EQ("PONG", Tube::tag_to_string(tag));
  EXPECT_EQ("world", data);

  // Only one connection replaced the dropped one
  EXPECT_EQ(2, server.count());

  client->shutdown();
  delete client;
}

int main(int argc, char **argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
