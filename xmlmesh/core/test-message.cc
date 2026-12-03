//==========================================================================
// ObTools::XMLMesh: test-message.cc
//
// Tests for the message source: the address of the client a message
// entered the mesh from, stamped by the server in the routing header -
// replacing any the sender put there, so it can't be forged
//
// Copyright (c) 2026 Paul Clark.  All rights reserved
// This code comes with NO WARRANTY and is subject to licence agreement
//==========================================================================

#include "ot-xmlmesh.h"
#include <gtest/gtest.h>
#include <vector>

namespace {

using namespace std;
using namespace ObTools;

const Net::EndPoint tv(Net::IPAddress("10.19.3.4"), 51234);
const Net::EndPoint local(Net::IPAddress("127.0.0.1"), 40000);

size_t count_of(const string& text, const string& what)
{
  size_t n = 0;
  for(auto p = text.find(what); p != string::npos;
      p = text.find(what, p + what.size()))
    n++;
  return n;
}

//--------------------------------------------------------------------------
// A message nobody has stamped has no source
TEST(XMLMeshMessageTest, TestNoSourceByDefault)
{
  XMLMesh::Message msg("test.subject", "<x:test xmlns:x='urn:test'/>");
  EXPECT_EQ(Net::EndPoint(), msg.get_source());

  XMLMesh::Message incoming(msg.to_text());
  EXPECT_EQ(Net::EndPoint(), incoming.get_source());
}

//--------------------------------------------------------------------------
// A stamped source is read back, and travels with the message text
TEST(XMLMeshMessageTest, TestSourceRoundTrip)
{
  XMLMesh::Message msg("test.subject", "<x:test xmlns:x='urn:test'/>");
  msg.set_source(tv);
  EXPECT_EQ(tv, msg.get_source());

  XMLMesh::Message incoming(msg.to_text());
  EXPECT_EQ(tv, incoming.get_source());
  EXPECT_EQ("test.subject", incoming.get_subject());
}

//--------------------------------------------------------------------------
// Stamping replaces any source already there - e.g. one a client sent
// to pass itself off as local
TEST(XMLMeshMessageTest, TestSourceReplacesForgedOne)
{
  XMLMesh::Message forged("test.subject", "<x:test xmlns:x='urn:test'/>");
  forged.set_source(local);

  // As received by the server, from the TV
  XMLMesh::Message incoming(forged.to_text());
  incoming.set_source(tv);
  const auto text = incoming.to_text();
  EXPECT_EQ(1u, count_of(text, "10.19.3.4")) << text;
  EXPECT_EQ(0u, count_of(text, "127.0.0.1")) << text;

  XMLMesh::Message delivered(text);
  EXPECT_EQ(tv, delivered.get_source());
}

//--------------------------------------------------------------------------
// Stamping leaves the rest of the message alone
TEST(XMLMeshMessageTest, TestSourceLeavesMessageAlone)
{
  XMLMesh::Message msg("test.subject", "<x:test xmlns:x='urn:test' a='1'/>",
                       true, "ref-1");
  const auto id = msg.get_id();
  msg.set_source(tv);

  XMLMesh::Message incoming(msg.to_text());
  EXPECT_EQ("test.subject", incoming.get_subject());
  EXPECT_EQ(id, incoming.get_id());
  EXPECT_TRUE(incoming.get_rsvp());
  EXPECT_EQ("ref-1", incoming.get_ref());
  EXPECT_EQ("1", incoming.get_body()["a"]);
}

//--------------------------------------------------------------------------
// Received message text, as the bindings send it, with the given extra
// routing attributes and body
string received_text(const string& routing_attrs,
                     const string& body = "<t:test xmlns:t='urn:test'/>")
{
  return "<?xml version='1.0'?>\n"
    "<env:Envelope xmlns:env='http://www.w3.org/2003/05/soap-envelope'"
    " xmlns:x='http://obtools.com/ns/xmlmesh'>\n"
    "  <env:Header>\n"
    "    <x:routing env:mustUnderstand='true' env:relay='true'"
    " x:id='id-1' x:subject='test.subject'" + routing_attrs + "/>\n"
    "  </env:Header>\n"
    "  <env:Body>\n"
    "    " + body + "\n"
    "  </env:Body>\n"
    "</env:Envelope>\n";
}

//--------------------------------------------------------------------------
// Stamping a received message changes nothing else in its text - so
// clients that keep whitespace (unlike our parser) still see it
TEST(XMLMeshMessageTest, TestSourceKeepsTextAsIs)
{
  const auto body = "<t:test xmlns:t='urn:test'>Two  spaces,\n"
                    "  a newline &amp; an entity</t:test>";
  XMLMesh::Message incoming(received_text("", body));
  incoming.set_source(tv);
  EXPECT_EQ(received_text(" x:source=\"10.19.3.4:51234\"", body),
            incoming.to_text());
  EXPECT_EQ(tv, incoming.get_source());

  // And as parsed elsewhere
  XMLMesh::Message delivered(incoming.to_text());
  EXPECT_EQ(tv, delivered.get_source());
  EXPECT_EQ("id-1", delivered.get_id());
}

//--------------------------------------------------------------------------
// A forged source in the text is replaced in place
TEST(XMLMeshMessageTest, TestSourceReplacesForgedOneInText)
{
  XMLMesh::Message incoming(received_text(" x:source='127.0.0.1:1'"));
  incoming.set_source(tv);
  EXPECT_EQ(received_text(" x:source=\"10.19.3.4:51234\""),
            incoming.to_text());

  XMLMesh::Message delivered(incoming.to_text());
  EXPECT_EQ(tv, delivered.get_source());
}

//--------------------------------------------------------------------------
// Forgeries the text can't be stamped in place for are still replaced,
// with the text regenerated
TEST(XMLMeshMessageTest, TestSourceReplacesHiddenForgeries)
{
  const vector<string> forgeries =
  {
    // Another prefix for the XMLMesh namespace
    received_text(" xmlns:m='http://obtools.com/ns/xmlmesh'"
                  " m:source='127.0.0.1:1'"),
    // A routing header in a comment before the real one
    "<env:Envelope xmlns:env='http://www.w3.org/2003/05/soap-envelope'"
    " xmlns:x='http://obtools.com/ns/xmlmesh'>"
    "<!-- <env:Header><x:routing x:id='id-1' x:subject='test.subject'/> -->"
    "<env:Header><x:routing x:id='id-1' x:subject='test.subject'"
    " x:source='127.0.0.1:1'/></env:Header>"
    "<env:Body><t:test xmlns:t='urn:test'/></env:Body></env:Envelope>",
    // A processing instruction the parser doesn't end where it seems to
    "<?pi ?\?><env:Envelope><env:Header><x:routing x:id='id-1'"
    " x:subject='test.subject' x:source='127.0.0.1:1'/>"
    "</env:Header><env:Body/></env:Envelope> ?>"
    "<env:Envelope xmlns:env='http://www.w3.org/2003/05/soap-envelope'"
    " xmlns:x='http://obtools.com/ns/xmlmesh'>"
    "<env:Header><x:routing x:id='id-1' x:subject='test.subject'"
    " x:source='127.0.0.1:1'/></env:Header>"
    "<env:Body><t:test xmlns:t='urn:test'/></env:Body></env:Envelope>",
    // A copy of the routing header in an element before the header
    "<env:Envelope xmlns:env='http://www.w3.org/2003/05/soap-envelope'"
    " xmlns:x='http://obtools.com/ns/xmlmesh'>"
    "<x:decoy><x:routing x:id='id-1' x:subject='test.subject'"
    " x:source='127.0.0.1:1'/></x:decoy>"
    "<env:Header><x:routing x:id='id-1' x:subject='test.subject'"
    " x:source='127.0.0.1:1'/></env:Header>"
    "<env:Body><t:test xmlns:t='urn:test'/></env:Body></env:Envelope>",
    // Another header first
    "<env:Envelope xmlns:env='http://www.w3.org/2003/05/soap-envelope'"
    " xmlns:x='http://obtools.com/ns/xmlmesh'>"
    "<env:Header><x:other x:source='127.0.0.1:2'/>"
    "<x:routing x:id='id-1' x:subject='test.subject'"
    " x:source='127.0.0.1:1'/></env:Header>"
    "<env:Body><t:test xmlns:t='urn:test'/></env:Body></env:Envelope>",
  };

  for(const auto& forgery: forgeries)
  {
    XMLMesh::Message forged(forgery);
    ASSERT_EQ(Net::EndPoint(Net::IPAddress("127.0.0.1"), 1),
              forged.get_source()) << forgery;

    XMLMesh::Message incoming(forgery);
    incoming.set_source(tv);
    EXPECT_EQ(tv, incoming.get_source());

    const auto text = incoming.to_text();
    XMLMesh::Message delivered(text);
    EXPECT_EQ(tv, delivered.get_source()) << text;
    EXPECT_EQ("id-1", delivered.get_id()) << text;
    EXPECT_EQ("test.subject", delivered.get_subject()) << text;
    // At least the one in the routing header is gone - decoys elsewhere
    // may or may not be, and don't matter
    EXPECT_LT(count_of(text, "127.0.0.1:1"),
              count_of(forgery, "127.0.0.1:1")) << text;
  }
}

//--------------------------------------------------------------------------
// Only a dotted quad and port is read as a source - never a name to look
// up
TEST(XMLMeshMessageTest, TestBadSourcesAreIgnored)
{
  for(const auto& bad: {"localhost:1", "10.19.3.4", "10.19.3:1",
                        "10.19.3.256:1", "10.19.3.4:65536", "10.19.3.4:1x",
                        "10.19.3.4.5:1", "1019.3.4.5:1", "10.19.3.4:",
                        ":1", "", "0x7f.0.0.1:1"})
  {
    XMLMesh::Message msg(received_text(string(" x:source='") + bad + "'"));
    EXPECT_EQ(Net::EndPoint(), msg.get_source()) << bad;
  }

  XMLMesh::Message msg(received_text(" x:source='0.0.0.0:65535'"));
  EXPECT_EQ(Net::EndPoint(Net::IPAddress(0u), 65535), msg.get_source());
}

} // anonymous namespace

int main(int argc, char **argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
