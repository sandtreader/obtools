//==========================================================================
// ObTools::XMLMesh:Server: test-source.cc
//
// Tests that the server stamps every message entering the mesh with its
// source - the address of the connection it came from - at the OTMP and
// HTTP entrances and on mesh links, replacing any a client forged
//
// Runs a server on free local ports, with a recording service routed from
// each entrance
//
// Copyright (c) 2026 Paul Clark.  All rights reserved
// This code comes with NO WARRANTY and is subject to licence agreement
//==========================================================================

#include "server.h"
#include "ot-xmlmesh-client-otmp.h"
#include "ot-web.h"
#include "ot-text.h"
#include "ot-time.h"
#include <gtest/gtest.h>
#include <unistd.h>
#include <stdio.h>
#include <vector>

namespace ObTools { namespace XMLMesh {

//==========================================================================
// Service recording the messages it gets
MT::Mutex recorded_mutex;
vector<string> recorded;

class RecorderService: public Service
{
public:
  RecorderService(const XML::Element& cfg): Service(cfg) {}

  bool handle(RoutingMessage& msg) override
  {
    if (msg.type == RoutingMessage::MESSAGE && !msg.reversing)
    {
      MT::Lock lock(recorded_mutex);
      recorded.push_back(msg.message.get_text());
    }
    return false;
  }
};

OT_XMLMESH_REGISTER_SERVICE(RecorderService, "test-recorder");

}} // namespaces

namespace {

using namespace std;
using namespace ObTools;

const Net::IPAddress localhost("127.0.0.1");

// What a client claims to be
const Net::EndPoint forged(Net::IPAddress("10.1.2.3"), 4);

int otmp_port = 0;
int http_port = 0;

//--------------------------------------------------------------------------
// Get the text of the recorded message with the given ID, waiting up to
// 'timeout' seconds for it - empty if none
string wait_for_message(const string& id, double timeout = 5)
{
  const auto start = Time::Stamp::now();
  for(;;)
  {
    {
      MT::Lock lock(XMLMesh::recorded_mutex);
      for(const auto& text: XMLMesh::recorded)
        if (XMLMesh::Message(text).get_id() == id) return text;
    }

    if ((Time::Stamp::now()-start).seconds() > timeout) return "";
    usleep(10000);
  }
}

//--------------------------------------------------------------------------
// Test message with a forged source
XMLMesh::Message forged_message(const string& subject)
{
  XMLMesh::Message msg(subject, "<t:test xmlns:t='urn:test'/>");
  msg.set_source(forged);
  return msg;
}

//==========================================================================
// Server running on free ports
class ServerEnvironment: public ::testing::Environment
{
public:
  void SetUp() override
  {
    // Find two free ports - holding both so they differ
    {
      Net::TCPSocket s1, s2;
      ASSERT_TRUE(s1.bind(0));
      ASSERT_TRUE(s2.bind(0));
      otmp_port = s1.local().port;
      http_port = s2.local().port;
    }

    const auto otmp_port_s = Text::itos(otmp_port);
    const auto http_port_s = Text::itos(http_port);

    Init::Sequence::run();
    XML::Configuration config;
    ASSERT_TRUE(config.read_text(
      "<xmlmesh>"
      "  <services>"
      "    <otmp-server id='otmp' port='" + otmp_port_s + "'/>"
      "    <http-server id='http' port='" + http_port_s + "'/>"
      "    <publisher id='publisher'/>"
      "    <otmp-client id='uplink' server='127.0.0.1' port='"
           + otmp_port_s + "'>"
      "      <subscription subject='link.*'/>"
      "    </otmp-client>"
      "    <test-recorder id='recorder'/>"
      "  </services>"
      "  <routes>"
      "    <route from='otmp' to='recorder' subject='test.*'/>"
      "    <route from='http' to='recorder' subject='test.*'/>"
      "    <route from='otmp' to='publisher'/>"
      "    <route from='uplink' to='recorder' subject='link.*'/>"
      "  </routes>"
      "</xmlmesh>", "xmlmesh"));

    XMLMesh::server.read_config(config);
    ASSERT_EQ(0, XMLMesh::server.pre_run());
  }

  // Note no TearDown - see main()
};

//--------------------------------------------------------------------------
// A message posted to the HTTP server gets the HTTP client's address
TEST(XMLMeshServerSourceTest, TestHTTPMessageGetsClientAddress)
{
  const auto msg = forged_message("test.http");

  Web::HTTPClient http(Net::EndPoint(localhost, http_port));
  string response;
  EXPECT_EQ(200, http.post(Web::URL("http://127.0.0.1:"
                                    + Text::itos(http_port) + "/send"),
                           msg.to_text(), "application/soap+xml",
                           response));
  const auto client = http.get_last_local_address();
  ASSERT_EQ(localhost, client.host);

  const auto text = wait_for_message(msg.get_id());
  ASSERT_FALSE(text.empty());
  XMLMesh::Message received(text);
  EXPECT_EQ(client, received.get_source());
  EXPECT_EQ(string::npos, text.find(forged.host.get_dotted_quad())) << text;
  EXPECT_EQ("test.http", received.get_subject());
}

//--------------------------------------------------------------------------
// The rest of a message's text goes through as it was sent - as the
// bindings send it, with whitespace our parser wouldn't keep
TEST(XMLMeshServerSourceTest, TestHTTPMessageTextIsKept)
{
  const auto text = [](const string& source)
  {
    return
      "<env:Envelope xmlns:env='http://www.w3.org/2003/05/soap-envelope'"
      " xmlns:x='http://obtools.com/ns/xmlmesh'>\n"
      "  <env:Header>\n"
      "    <x:routing env:mustUnderstand='true' env:relay='true'"
      " x:id='kept-1' x:subject='test.kept'" + source + "/>\n"
      "  </env:Header>\n"
      "  <env:Body>\n"
      "    <t:test xmlns:t='urn:test'>Two  spaces\nand a newline</t:test>\n"
      "  </env:Body>\n"
      "</env:Envelope>\n";
  };

  Web::HTTPClient http(Net::EndPoint(localhost, http_port));
  string response;
  EXPECT_EQ(200, http.post(Web::URL("http://127.0.0.1:"
                                    + Text::itos(http_port) + "/send"),
                           text(" x:source='" + forged.str() + "'"),
                           "application/soap+xml", response));
  const auto client = http.get_last_local_address();

  EXPECT_EQ(text(" x:source=\"" + client.str() + "\""),
            wait_for_message("kept-1"));
}

//--------------------------------------------------------------------------
// A message sent to the OTMP server gets the OTMP client's address
TEST(XMLMeshServerSourceTest, TestOTMPMessageGetsClientAddress)
{
  const auto msg = forged_message("test.otmp");

  XMLMesh::OTMPClient client(Net::EndPoint(localhost, otmp_port));
  ASSERT_TRUE(client.send(msg));

  const auto text = wait_for_message(msg.get_id());
  ASSERT_FALSE(text.empty());
  XMLMesh::Message received(text);
  const auto source = received.get_source();
  EXPECT_EQ(localhost, source.host);
  EXPECT_NE(0, source.port);
  EXPECT_NE(otmp_port, source.port);
  EXPECT_EQ(string::npos, text.find(forged.host.get_dotted_quad())) << text;
  EXPECT_EQ("test.otmp", received.get_subject());
}

//--------------------------------------------------------------------------
// A message received over a mesh link gets the address of the server at the
// other end, whatever source that gave it
TEST(XMLMeshServerSourceTest, TestLinkedMessageGetsServerAddress)
{
  XMLMesh::OTMPClient client(Net::EndPoint(localhost, otmp_port));

  // Keep sending until the link has subscribed and passes one through
  string text;
  for(auto i=0; i<50 && text.empty(); i++)
  {
    const auto msg = forged_message("link.test");
    ASSERT_TRUE(client.send(msg));
    text = wait_for_message(msg.get_id(), 0.2);
  }

  ASSERT_FALSE(text.empty());
  XMLMesh::Message received(text);
  EXPECT_EQ(Net::EndPoint(localhost, otmp_port), received.get_source());
  EXPECT_EQ(string::npos, text.find(forged.host.get_dotted_quad())) << text;
  EXPECT_EQ("link.test", received.get_subject());
}

} // anonymous namespace

int main(int argc, char **argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  ::testing::AddGlobalTestEnvironment(new ServerEnvironment);
  const auto result = RUN_ALL_TESTS();

  // Exit without shutting the server down: OTMPClientService::shutdown()
  // hangs joining its thread if that is resubscribing, which it starts
  // doing when its transport shuts down, and Client::request() never gives
  // up waiting for a response
  fflush(stdout);
  fflush(stderr);
  _exit(result);
}
