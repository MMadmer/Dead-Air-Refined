// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What comes over the network: the answers of the services and the descriptors of released modules.
#include "../fuzz.h"

#include "xrNet/Encoding.h"
#include "xrNet/Json.h"
#include "xrNet/Url.h"
#include "xrServices/ModRelease.h"

FUZZ(json)
{
    if (const auto value = Net::Json::Parse(fuzz::text(bytes)))
    {
        value->Text("tag_name");
        value->Unsigned("size");
        for (const auto& [name, member] : value->Members())
            member.Bool(name);
    }
}
SEEDS(json)
{
    seeds.add(R"({"tag_name": "1.0", "draft": false, "assets": [{"name": "a.zip", "size": 12, "digest": "sha256:00"}]})");
    seeds.add(R"([null, -1.5e3, "\u0416\ud83d\ude00\n", {}, []])");
}

FUZZ(url)
{
    const std::string text = fuzz::text(bytes);
    Net::Url url;
    if (Net::ParseUrl(text, url))
        url.Loopback();
    Net::LoopbackAddress(text);
    Net::LoopbackBase(text);
    std::vector<std::uint8_t> decoded;
    Net::DecodeBase64Url(text, decoded);
}
SEEDS(url)
{
    seeds.add("https://api.example.com:8443/repos?per_page=100#top");
    seeds.add("http://[::1]:8080/");
    seeds.add("aGVsbG8_d29ybGQt");
}

namespace
{
const std::string DIGEST(64, 'a');
}

// The descriptor of a release, a zero byte, and the index of its files.
FUZZ(mod_release)
{
    const std::string whole = fuzz::text(bytes);
    const size_t end = std::min(whole.find('\0'), whole.size());
    ModRelease::Descriptor descriptor;
    xr_string error;
    if (!ModRelease::ParseDescriptor(std::string_view(whole).substr(0, end), descriptor, error))
        return;
    ModRelease::FileIndex index;
    ModRelease::ParseFileIndex(std::string_view(whole).substr(std::min(end + 1, whole.size())), descriptor, index, error);
}
SEEDS(mod_release)
{
    std::string release = "[release]\nschema = 1\nid = foreign\nversion = 1.0.1\nfiles = 1\nunpacked = 5\nindex = foreign-1.0.1.files, 220, " +
        DIGEST + "\n\n[packages]\nforeign-1.0.1.zip = 400, " + DIGEST + "\n\n[card]\nname = Foreign\ntags = weapons\n";
    release.push_back('\0');
    seeds.add(release + "xms-files 1\npack foreign-1.0.1.zip\nfile " + DIGEST + " 5 1 60 5 0 mod.ltx\n");
}
