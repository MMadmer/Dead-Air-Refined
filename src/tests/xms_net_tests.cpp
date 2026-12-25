// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// Whom a script of a module may ask over the network (xrGame/level/xms_net.h): public servers, judged by the address as it is parsed.

#include "xrCore/xrCore.h"
#include "xrGame/level/xms_net.h"

#include "check.h"

namespace
{
bool allowed(pcstr url)
{
    xr_string why;
    return XmsNet::PublicAddress(url, why);
}

bool refused(pcstr url, pcstr reason)
{
    xr_string why;
    return !XmsNet::PublicAddress(url, why) && why.find(reason) != xr_string::npos;
}
} // namespace

TEST(xms_net, scripts_ask_public_servers_alone)
{
    CHECK(allowed("https://api.example.com/v1?key=1"));
    CHECK(allowed("https://example.com:8443"));

    CHECK(refused("http://example.com/", "https://"));
    CHECK(refused("ftp://example.com/", "https://"));
    CHECK(refused("", "https://"));
    CHECK(refused("https://user@example.com/", "user name"));
    CHECK(refused("https://example.com:80/", "port"));

    for (const pcstr url : {"https://localhost/", "https://127.0.0.1/", "https://192.168.0.1/", "https://printer/",
             "https://router.lan/", "https://PRINTER.LOCAL/", "https://example.com./", "https://a..example.com/"})
        CHECK(refused(url, "public server"), "%s", url);
    CHECK(!allowed("https://[::1]/"));
    CHECK(!allowed("https://-example.com/"));
}

// The text up to the '@' looks like a public server, and the request would go to this computer.
TEST(xms_net, an_address_is_judged_as_it_is_parsed)
{
    CHECK(!allowed("https://example.com:443@127.0.0.1/"));
    CHECK(!allowed("https://example.com\\@127.0.0.1/"));
}
