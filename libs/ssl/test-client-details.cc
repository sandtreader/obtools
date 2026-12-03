//==========================================================================
// ObTools::SSL: test-client-details.cc
//
// Tests for SSL::ClientDetails - credentials it carries are never logged
//
// Copyright (c) 2026 Paul Clark.  All rights reserved
// This code comes with NO WARRANTY and is subject to licence agreement
//==========================================================================

#include "ot-ssl.h"
#include <gtest/gtest.h>
#include <sstream>

namespace {

using namespace std;
using namespace ObTools;

//--------------------------------------------------------------------------
// Written to a stream (as in logs), the Authorization isn't included
TEST(ClientDetailsTest, TestAuthorizationNotWrittenToStream)
{
  SSL::ClientDetails client(Net::EndPoint(Net::IPAddress("10.0.0.1"), 1234),
                            "client-cn");
  client.authorization = "Bearer SECRET-TOKEN";
  ostringstream oss;
  oss << client;
  EXPECT_EQ(string::npos, oss.str().find("SECRET-TOKEN")) << oss.str();
  EXPECT_NE(string::npos, oss.str().find("10.0.0.1")) << oss.str();
  EXPECT_NE(string::npos, oss.str().find("client-cn")) << oss.str();
}

//--------------------------------------------------------------------------
// Without one it is empty
TEST(ClientDetailsTest, TestNoAuthorizationByDefault)
{
  SSL::ClientDetails client(Net::EndPoint(Net::IPAddress("10.0.0.1"), 1234));
  EXPECT_TRUE(client.authorization.empty());
}

} // anonymous namespace

int main(int argc, char **argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
