//==========================================================================
// ObTools::Web: test-http-server.cc
//
// Tests for the HTTP server passing each request's Authorization header
// through to its handlers in the client details, for them to check
//
// Copyright (c) 2026 Paul Clark.  All rights reserved
// This code comes with NO WARRANTY and is subject to licence agreement
//==========================================================================

#include "ot-web.h"
#include <gtest/gtest.h>
#include <sstream>

namespace {

using namespace std;
using namespace ObTools;

// Log output, for checking what's logged - the logger owns its channels
// and can't disconnect them, so connect once and keep it
ostringstream& log_out()
{
  static ostringstream *out = nullptr;
  if (!out)
  {
    out = new ostringstream;
    Log::logger.connect(new Log::StreamChannel{out});
  }
  return *out;
}

// URL handler recording the client details each request was handled with
class RecordingHandler: public Web::URLHandler
{
public:
  MT::Mutex mutex;
  vector<SSL::ClientDetails> seen;
  vector<string> seen_headers;   // Each request's own Authorization header

  RecordingHandler(): Web::URLHandler("*") {}

  bool handle_request(const Web::HTTPMessage& request,
                      Web::HTTPMessage& response,
                      const SSL::ClientDetails& client) override
  {
    MT::Lock lock(mutex);
    seen.push_back(client);
    seen_headers.push_back(request.headers.get("authorization"));
    response.body = "ok";
    return true;
  }
};

class HTTPServerTest: public ::testing::Test
{
protected:
  static const int port = 11141;
  Web::SimpleHTTPServer server{
    Net::EndPoint(Net::IPAddress("localhost"), port)};
  RecordingHandler *handler = new RecordingHandler;  // Server deletes it
  unique_ptr<Net::TCPServerThread> server_thread;

  void SetUp() override
  {
    ASSERT_FALSE(!server);
    server.add(handler);
    server_thread.reset(new Net::TCPServerThread(server));
  }

  void TearDown() override
  {
    server.shutdown();
    server_thread.reset();
  }

  // GET / through the given client, with the given Authorization header
  // (none if empty) - returns the response code, -1 if it failed
  int get(Web::HTTPClient& client, const string& authorization)
  {
    Web::URL url("http://localhost:" + to_string(port) + "/");
    Web::HTTPMessage request("GET", url);
    if (!authorization.empty())
      request.headers.put("authorization", authorization);
    Web::HTTPMessage response;
    if (!client.fetch(request, response)) return -1;
    return response.code;
  }

  // Authorizations the handler saw, in order
  vector<string> seen_authorizations()
  {
    MT::Lock lock(handler->mutex);
    vector<string> auths;
    for(const auto& client: handler->seen)
      auths.push_back(client.authorization);
    return auths;
  }
};

//--------------------------------------------------------------------------
// A Bearer token reaches the handler as the whole header value
TEST_F(HTTPServerTest, TestHandlerSeesBearerAuthorization)
{
  Web::HTTPClient client(Net::EndPoint(Net::IPAddress("localhost"), port));
  EXPECT_EQ(200, get(client, "Bearer abc.def.ghi"));
  EXPECT_EQ(vector<string>{"Bearer abc.def.ghi"}, seen_authorizations());
}

//--------------------------------------------------------------------------
// Other schemes are passed through untouched, for the handler to judge
TEST_F(HTTPServerTest, TestHandlerSeesOtherAuthorizationSchemes)
{
  Web::HTTPClient client(Net::EndPoint(Net::IPAddress("localhost"), port));
  EXPECT_EQ(200, get(client, "Basic dXNlcjpwYXNz"));
  EXPECT_EQ(vector<string>{"Basic dXNlcjpwYXNz"}, seen_authorizations());
}

//--------------------------------------------------------------------------
// Without an Authorization header the handler sees none
TEST_F(HTTPServerTest, TestNoAuthorizationIsEmpty)
{
  Web::HTTPClient client(Net::EndPoint(Net::IPAddress("localhost"), port));
  EXPECT_EQ(200, get(client, ""));
  EXPECT_EQ(vector<string>{""}, seen_authorizations());
}

//--------------------------------------------------------------------------
// The client's address etc. still reach the handler alongside it
TEST_F(HTTPServerTest, TestHandlerStillSeesClientAddress)
{
  Web::HTTPClient client(Net::EndPoint(Net::IPAddress("localhost"), port));
  EXPECT_EQ(200, get(client, "Bearer abc.def.ghi"));
  MT::Lock lock(handler->mutex);
  ASSERT_EQ(1u, handler->seen.size());
  EXPECT_EQ(Net::IPAddress("127.0.0.1"), handler->seen[0].address.host);
}

//--------------------------------------------------------------------------
// Each request on a persistent connection carries its own Authorization -
// one request's isn't left for the next
TEST_F(HTTPServerTest, TestAuthorizationPerRequestOnPersistentConnection)
{
  Web::HTTPClient client(Net::EndPoint(Net::IPAddress("localhost"), port));
  client.enable_persistence();
  EXPECT_EQ(200, get(client, "Bearer first"));
  EXPECT_EQ(200, get(client, ""));
  EXPECT_EQ(200, get(client, "Bearer third"));
  EXPECT_EQ((vector<string>{"Bearer first", "", "Bearer third"}),
            seen_authorizations());

  // Really on one connection
  MT::Lock lock(handler->mutex);
  ASSERT_EQ(3u, handler->seen.size());
  EXPECT_EQ(handler->seen[0].address.port, handler->seen[1].address.port);
  EXPECT_EQ(handler->seen[0].address.port, handler->seen[2].address.port);
}

//--------------------------------------------------------------------------
// The Authorization header's value (a credential) is never logged, even
// when request headers are logged at debug level
TEST_F(HTTPServerTest, TestAuthorizationNotLogged)
{
  log_out().str("");
  Web::HTTPClient client(Net::EndPoint(Net::IPAddress("localhost"), port),
                         "header-logging-test");
  EXPECT_EQ(200, get(client, "Bearer SECRET-TOKEN"));

  const auto log = log_out().str();
  EXPECT_EQ(string::npos, log.find("SECRET-TOKEN")) << log;
#if OBTOOLS_LOG_DEBUG
  // The other headers are still logged, and that there was one
  EXPECT_NE(string::npos, log.find("header-logging-test")) << log;
  EXPECT_NE(string::npos, log.find("authorization")) << log;
#endif

  // Only the log is redacted - the handler still gets the real header
  MT::Lock lock(handler->mutex);
  EXPECT_EQ(vector<string>{"Bearer SECRET-TOKEN"}, handler->seen_headers);
}

//--------------------------------------------------------------------------
// An auth check function refusing a request gets a 401 without calling
// the handler
TEST_F(HTTPServerTest, TestAuthCheckRefusalGives401WithoutHandler)
{
  server.set_auth_check([](Web::HTTPMessage&, Web::HTTPMessage&,
                           const SSL::ClientDetails&) { return false; });
  Web::HTTPClient client(Net::EndPoint(Net::IPAddress("localhost"), port));
  EXPECT_EQ(401, get(client, "Bearer abc.def.ghi"));
  EXPECT_TRUE(seen_authorizations().empty());
}

//--------------------------------------------------------------------------
// The auth check function sees the request's Authorization and can set its
// own response
TEST_F(HTTPServerTest, TestAuthCheckSeesAuthorizationAndSetsResponse)
{
  MT::Mutex mutex;
  vector<string> checked;
  server.set_auth_check([&](Web::HTTPMessage&, Web::HTTPMessage& response,
                            const SSL::ClientDetails& client)
  {
    MT::Lock lock(mutex);
    checked.push_back(client.authorization);
    if (client.authorization == "Bearer good") return true;
    response.code = 401;
    response.reason = "Unauthorized";
    response.headers.put("WWW-Authenticate",
                         "Bearer error=\"invalid_token\"");
    return false;
  });

  Web::HTTPClient client(Net::EndPoint(Net::IPAddress("localhost"), port));
  Web::URL url("http://localhost:" + to_string(port) + "/");
  Web::HTTPMessage request("GET", url);
  request.headers.put("authorization", "Bearer bad");
  Web::HTTPMessage response;
  ASSERT_TRUE(client.fetch(request, response));
  EXPECT_EQ(401, response.code);
  EXPECT_EQ("Bearer error=\"invalid_token\"",
            response.headers.get("www-authenticate"));
  EXPECT_TRUE(seen_authorizations().empty());

  // Accepted - the handler runs
  Web::HTTPClient client2(Net::EndPoint(Net::IPAddress("localhost"), port));
  EXPECT_EQ(200, get(client2, "Bearer good"));
  EXPECT_EQ(vector<string>{"Bearer good"}, seen_authorizations());

  MT::Lock lock(mutex);
  EXPECT_EQ((vector<string>{"Bearer bad", "Bearer good"}), checked);
}

//--------------------------------------------------------------------------
// With no auth check function, everything gets to the handler
TEST_F(HTTPServerTest, TestNoAuthCheckRunsHandler)
{
  Web::HTTPClient client(Net::EndPoint(Net::IPAddress("localhost"), port));
  EXPECT_EQ(200, get(client, "Bearer anything"));
  EXPECT_EQ(vector<string>{"Bearer anything"}, seen_authorizations());
}

} // anonymous namespace

int main(int argc, char **argv)
{
  if (argc > 1 && string(argv[1]) == "-v")
  {
    auto chan_err = new Log::StreamChannel{&cerr};
    Log::logger.connect(chan_err);
  }

  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
