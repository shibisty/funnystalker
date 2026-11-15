// net1074 (RL1): политика права SDK (xrNetServer/NET_Rights.h).
#include "tests.h"

#include "Core/xrCore/net/NET_Rights.h"

using netrights::decide_sdk_grant;
using netrights::granted;
using netrights::SdkGrant;

TEST_CASE("sdk right: not requested is denied even on loopback")
{
    CHECK(decide_sdk_grant(false, "", "", true, false) == SdkGrant::denied_not_requested);
    CHECK(!granted(decide_sdk_grant(false, "pw", "pw", true, false)));
}

TEST_CASE("sdk right: no server password - loopback only")
{
    CHECK(decide_sdk_grant(true, "", "", true, false) == SdkGrant::granted_loopback);
    CHECK(decide_sdk_grant(true, "", "anything", false, false) == SdkGrant::denied_remote_no_password);
    CHECK(decide_sdk_grant(true, nullptr, nullptr, false, false) == SdkGrant::denied_remote_no_password);
}

TEST_CASE("sdk right: server password decides, loopback does not bypass it")
{
    CHECK(decide_sdk_grant(true, "pw", "pw", false, false) == SdkGrant::granted_password);
    CHECK(decide_sdk_grant(true, "pw", "bad", false, false) == SdkGrant::denied_bad_password);
    CHECK(decide_sdk_grant(true, "pw", "", true, false) == SdkGrant::denied_bad_password);
    CHECK(decide_sdk_grant(true, "pw", nullptr, true, false) == SdkGrant::denied_bad_password);
}

TEST_CASE("sdk right: host client always has it")
{
    CHECK(decide_sdk_grant(false, "pw", "", false, true) == SdkGrant::granted_by_host);
}
