//==========================================================================
// ObTools::XMLMesh: test-mclient.cc
//
// Test harness for XMLMesh multi-threaded client
//
// Copyright (c) 2016 Paul Clark.  All rights reserved
// This code comes with NO WARRANTY and is subject to licence agreement
//==========================================================================

#include <gtest/gtest.h>
#include "ot-xmlmesh-client-otmp.h"
#include <unistd.h>

using namespace std;
using namespace ObTools;

TEST(XMLMeshMultiClientTests, TestMultiClientExitsReasonablyQuickly)
{
  const auto host = "localhost";
  int port = XMLMesh::OTMP::DEFAULT_PORT;

  Net::IPAddress addr(host);
  ASSERT_FALSE(!addr);
  Net::EndPoint server(addr, port);

  auto client = new XMLMesh::OTMPMultiClient(server);

  Time::Stamp start = Time::Stamp::now();
  delete client;
  Time::Duration taken = Time::Stamp::now()-start;
  ASSERT_LE(taken.seconds(), 1.0);
}

//--------------------------------------------------------------------------
// Message handlers served over the mesh get the message's source (stamped
// by the server) as the client address, with the '#xmlmesh' user - so
// access rules can tell local clients from remote ones

struct Context {};

// Handler recording the client details it was called with
class RecordingHandler: public ObTools::Message::Handler<Context>
{
public:
  vector<SSL::ClientDetails> seen;

  RecordingHandler():
    ObTools::Message::Handler<Context>(XML::Element("test"), "test", "t",
                                       "urn:test")
  {}

  void handle_message(Context&, const XML::Element&,
                      const SSL::ClientDetails& client,
                      XML::Element&) override
  {
    seen.push_back(client);
  }
};

// Disconnect a subscriber, which the client then deletes - they abort if
// destroyed otherwise
void disconnect(XMLMesh::MultiClient& client, XMLMesh::Subscriber *subscriber)
{
  client.prepare_shutdown();  // Don't wait for a response
  subscriber->disconnect();
}

TEST(XMLMeshMessageTransportTests, TestHandlerGetsMessageSource)
{
  Net::EndPoint server(Net::IPAddress("localhost"), 1);  // Never connects
  Context context;
  XMLMesh::OTMPMultiClient client(server);
  RecordingHandler handler;
  auto subscriber = new XMLMesh::MessageTransportSubscriber<Context>(
                          context, "test.subject", client, handler);

  XMLMesh::Message from_tv("test.subject.request",
                           "<t:test-request xmlns:t='urn:test'/>");
  const Net::EndPoint tv(Net::IPAddress("10.19.3.4"), 51234);
  from_tv.set_source(tv);
  XMLMesh::Message received(from_tv.to_text());
  subscriber->handle(received);
  disconnect(client, subscriber);

  ASSERT_EQ(1u, handler.seen.size());
  EXPECT_EQ(tv, handler.seen[0].address);
  EXPECT_EQ("#xmlmesh", handler.seen[0].cert_cn);
}

TEST(XMLMeshMessageTransportTests, TestHandlerWithoutSourceGetsNoAddress)
{
  Net::EndPoint server(Net::IPAddress("localhost"), 1);  // Never connects
  Context context;
  XMLMesh::OTMPMultiClient client(server);
  RecordingHandler handler;
  auto subscriber = new XMLMesh::MessageTransportSubscriber<Context>(
                          context, "test.subject", client, handler);

  XMLMesh::Message unstamped("test.subject.request",
                             "<t:test-request xmlns:t='urn:test'/>");
  XMLMesh::Message received(unstamped.to_text());
  subscriber->handle(received);
  disconnect(client, subscriber);

  ASSERT_EQ(1u, handler.seen.size());
  EXPECT_EQ(Net::EndPoint(), handler.seen[0].address);
  EXPECT_EQ("#xmlmesh", handler.seen[0].cert_cn);
}

//--------------------------------------------------------------------------
// Main
int main(int argc, char **argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}






