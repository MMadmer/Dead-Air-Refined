// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The network module without a network: addresses, encodings, texts, hashes, signatures, JSON, and what the client makes
// of a server that breaks off, forgets or refuses.

#include "net_server.h"

#include "xrNet/Client.h"
#include "xrNet/Crypto.h"
#include "xrNet/Encoding.h"
#include "xrNet/Hash.h"
#include "xrNet/Json.h"
#include "xrNet/Text.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <set>

using tests::Server;
using tests::client_of;

namespace
{
template <std::size_t Size>
std::array<std::uint8_t, Size> bytes_of(std::string_view hex)
{
    std::array<std::uint8_t, Size> out{};
    for (std::size_t i = 0; i != Size; ++i)
        std::from_chars(hex.data() + i * 2, hex.data() + i * 2 + 2, out[i], 16);
    return out;
}

struct Fetched
{
    Net::Outcome outcome{};
    std::string bytes;
    std::string error;
};

Fetched fetch(Server& server, Net::Asset& asset, std::uint64_t begin, std::uint64_t end, std::stop_token cancel = {})
{
    Net::Client client = client_of(server);
    Fetched out;
    out.outcome = Net::FetchRange(client, asset, begin, end, [&](const std::uint8_t* data, std::size_t size)
    {
        out.bytes.append(reinterpret_cast<const char*>(data), size);
        return true;
    }, cancel, out.error);
    return out;
}

const std::string kAsset = "the quick brown fox jumps over the lazy dog, twice a day";
const std::string kUrl = "https://example.com/asset";
} // namespace

TEST(net, an_address_is_read_in_its_parts)
{
    Net::Url url;
    CHECK(Net::ParseUrl("HTTPS://Example.COM/a/b?c=d#e", url));
    CHECK(url.Secure() && url.host == "example.com" && url.port == 443 && url.target == "/a/b?c=d" && !url.user);
    CHECK(Net::ParseUrl("http://127.0.0.1:8080", url));
    CHECK(!url.Secure() && url.Loopback() && url.port == 8080 && url.target == "/");
    CHECK(Net::ParseUrl("https://example.com?x=1", url) && url.host == "example.com" && url.target == "/?x=1");
    CHECK(Net::ParseUrl("http://[::1]:90/x", url) && url.host == "::1" && url.port == 90 && url.Loopback());
    CHECK(Net::ParseUrl("http://127.0.0.1:80@example.com/", url) && url.user && url.host == "example.com" && !url.Loopback());
    CHECK(Net::ParseUrl("http://127.0.0.1.example.com/", url) && !url.Loopback());
    for (const char* wrong : {"", "example.com", "ftp://example.com/", "https://", "https:///x", "https://a b/", "https://a\\b/",
             "https://a:0/", "https://a:70000/", "https://a:x/", "https://a:/", "https://[::1", "https://a/\r\nHost: b"})
        CHECK(!Net::ParseUrl(wrong, url), "%s", wrong);
}

TEST(net, a_test_server_is_this_computer_and_nothing_else)
{
    CHECK(Net::LoopbackBase("http://127.0.0.1:8000/anything") == "http://127.0.0.1:8000");
    CHECK(Net::LoopbackBase("http://LOCALHOST:81") == "http://localhost:81");
    CHECK(Net::LoopbackBase("http://[::1]:81/") == "http://[::1]:81");
    for (const char* wrong : {"https://127.0.0.1:8000", "http://example.com", "http://user@127.0.0.1:8000",
             "http://127.0.0.1:80@example.com", "http://localhost.example.com", ""})
        CHECK(Net::LoopbackBase(wrong).empty(), "%s", wrong);
}

TEST(net, bytes_as_text)
{
    const std::string text = "a?>~\xff";
    const std::span bytes(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
    CHECK(Net::Hex(bytes) == "613f3e7eff");
    CHECK(Net::EncodeBase64Url(bytes) == "YT8-fv8");
    std::vector<std::uint8_t> back;
    CHECK(Net::DecodeBase64Url("YT8-fv8=", back) && std::ranges::equal(back, bytes));
    CHECK(!Net::DecodeBase64Url("YT8+fv8", back) && !Net::DecodeBase64Url("YT8-fv9", back) && !Net::DecodeBase64Url("Y", back));
    CHECK(Net::EncodeForm("a b&\xd0\x9f-_.~") == "a%20b%26%D0%9F-_.~");
}

TEST(net, the_small_parts_of_a_text)
{
    CHECK(Net::Trim("\t a b \r") == "a b" && Net::Trim(" \t\r").empty() && Net::Trim("").empty());
    // a second line is seen by whoever does not call a line break a blank
    CHECK(Net::Trim(" a\n") == "a\n" && Net::Trim(" a\n", " \n") == "a");

    CHECK(Net::Lowered("AZ@[\xC0\xDF") == "az@[\xC0\xDF");
    CHECK(Net::SameWord("Content-Length", "content-lengtH") && !Net::SameWord("a", "ab") && !Net::SameWord("\xC0", "\xE0"));

    std::uint64_t number = 7;
    for (const std::string_view none : {"", " 1", "1 ", "+1", "-1", "0x1", "1.5", "18446744073709551616"})
        CHECK(!Net::ReadNumber(none, number) && number == 7, "%.*s", static_cast<int>(none.size()), none.data());
    CHECK(Net::ReadNumber("18446744073709551615", number) && number == 18446744073709551615u);
    int signed_number = 0;
    float fraction = 0.f;
    CHECK(Net::ReadNumber("-12", signed_number) && signed_number == -12 && Net::ReadNumber("0.25", fraction) && fraction == 0.25f);
}

TEST(net, sha256_of_known_messages)
{
    const auto of = [](const std::string& text) { return Net::HashText(text.data(), text.size()); };
    CHECK(of("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(of("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(of("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(of(std::string(1'000'000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST(net, a_digest_does_not_know_how_its_bytes_came)
{
    std::string text;
    for (int i = 0; i != 300; ++i)
        text += static_cast<char>(i * 7);
    for (std::size_t size = 0; size != text.size(); ++size)
    {
        const std::string whole = Net::HashText(text.data(), size);
        for (const std::size_t step : {1, 55, 64, 65})
        {
            Net::Sha256 digest;
            for (std::size_t at = 0; at < size; at += step)
                digest.Append(text.data() + at, std::min(step, size - at));
            Net::Sha256 copy = digest;
            CHECK(digest.Finish() == whole, "%zu by %zu", size, step);
            CHECK(copy.Finish() == whole);
        }
    }
}

TEST(net, a_file_is_hashed_whole_or_by_its_beginning)
{
    const std::filesystem::path path = tests::scratch_path() / "hash.bin";
    const std::string text(3'000'000, 'x');
    std::ofstream(path, std::ios::binary) << text;
    CHECK(Net::HashFile(path) == Net::HashText(text.data(), text.size()));
    CHECK(Net::HashFilePrefix(path, 1'500'000) == Net::HashText(text.data(), 1'500'000));
    CHECK(Net::HashFilePrefix(path, text.size()) == Net::HashFile(path));
    CHECK(Net::HashFilePrefix(path, text.size() + 1).empty());
    CHECK(Net::HashFile(path.parent_path() / "missing").empty());
    std::stop_source stop;
    stop.request_stop();
    CHECK(Net::HashFile(path, stop.get_token()).empty());
    std::filesystem::remove(path);
}

// RFC 6979, A.2.5: P-256 with SHA-256 over "sample".
TEST(net, a_signature_is_of_one_message_by_one_key)
{
    const auto key = bytes_of<64>("60fed4ba255a9d31c961eb74c6356d68c049b8923b61fa6ce669622e60f29fb6"
                                  "7903fe1008b8bc99a41ae9e95628bc64f2f1b20c2d7e9f5177a3c294d4462299");
    auto signature = bytes_of<64>("efd48b2aacb6a8fd1140dd9cd45e81d69d2c877b56aaf991c34d0ea84eaf3716"
                                  "f7cb1c942d657c41d436c7a1b6e29f65f3e900dbb9aff4064dc4ab2f843acda8");
    CHECK(Net::VerifyP256(key, "sample", signature));
    CHECK(!Net::VerifyP256(key, "simple", signature));
    signature[40] ^= 1;
    CHECK(!Net::VerifyP256(key, "sample", signature));
    CHECK(!Net::VerifyP256(std::array<std::uint8_t, 64>{}, "sample", signature));
}

// The sixteenth case of the specification of the mode.
TEST(net, what_was_sealed_opens_whole_or_not_at_all)
{
    const auto key = bytes_of<32>("feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308");
    const auto nonce = bytes_of<12>("cafebabefacedbaddecaf888");
    const auto header = bytes_of<20>("feedfacedeadbeeffeedfacedeadbeefabaddad2");
    const auto tag = bytes_of<16>("76fc6ece0f4e1768cddf8853bb2d551b");
    auto sealed = bytes_of<60>("522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa"
                               "8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f662");
    const auto plain = bytes_of<60>("d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a72"
                                    "1c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39");
    std::string text;
    CHECK(Net::OpenAes256Gcm(key, nonce, tag, header, sealed, text));
    CHECK(text == std::string_view(reinterpret_cast<const char*>(plain.data()), plain.size()));
    sealed[3] ^= 1;
    CHECK(!Net::OpenAes256Gcm(key, nonce, tag, header, sealed, text) && text.empty());
}

TEST(net, json_is_read_strictly)
{
    const auto json = Net::Json::Parse(R"( {"a": [1, -2.5e3, true, null], "s": "\u041f\ud83d\ude00\ud83d!\n", "o": {"n": 42}} )");
    CHECK(json.has_value());
    if (!json)
        return;
    const Net::Json* const list = json->Find("a");
    CHECK(list && list->Items().size() == 4 && list->Items()[0].Unsigned() == 1 && !list->Items()[1].Unsigned());
    CHECK(list && list->Items()[2].Bool() && list->Items()[3].Is(Net::Json::Type::Null));
    CHECK(json->Text("s") == "\xd0\x9f\xf0\x9f\x98\x80\xef\xbf\xbd!\n");
    CHECK(json->Find("o") && json->Find("o")->Unsigned("n") == 42 && json->Text("o").empty() && !json->Find("x"));
    CHECK(Net::Json::Parse("\"x\"") && Net::Json::Parse("[]") && Net::Json::Parse("{}"));
    CHECK(Net::Json::Parse(std::string(64, '[') + std::string(64, ']')));
    for (const std::string& wrong : {std::string(), std::string("{"), std::string("[1,]"), std::string("{\"a\" 1}"), std::string("[1] 2"),
             std::string("\"\\x\""), std::string("\"\\u12\""), std::string("\"open"), std::string("\"\\"), std::string("tru"),
             std::string("-"), std::string("1."), std::string("{a:1}"), std::string(65, '[') + std::string(65, ']')})
        CHECK(!Net::Json::Parse(wrong), "%s", wrong.c_str());
}

TEST(net, a_dropped_transfer_goes_on_where_it_stopped)
{
    Server server{kAsset, {{.breaks = 10}, {.status = 0}, {.breaks = 3}, {}}};
    Net::Asset asset{kUrl};
    const Fetched got = fetch(server, asset, 4, 40);
    CHECK(got.outcome == Net::Outcome::Done && got.bytes == kAsset.substr(4, 36) && got.error.empty());
    CHECK(asset.size == kAsset.size() && server.requests.size() == 4);
    CHECK(server.requests[1].headers[0].value == "bytes=14-39" && server.requests[3].headers[0].value == "bytes=17-39");
}

TEST(net, a_transfer_that_brings_nothing_ends)
{
    Server server{kAsset, {{.status = 0}}};
    Net::Asset asset{kUrl};
    const Fetched got = fetch(server, asset, 0, 10);
    CHECK(got.outcome == Net::Outcome::Failed && server.requests.size() == Net::MaximumAttempts && !got.error.empty());
}

TEST(net, a_server_that_answers_with_something_else_refuses)
{
    for (const unsigned status : {403u, 500u})
    {
        Server server{kAsset, {{.status = 0}, {.status = status}}};
        Net::Asset asset{kUrl};
        CHECK(fetch(server, asset, 0, 10).outcome == Net::Outcome::Refused && server.requests.size() == Net::MaximumAttempts);
    }
    // An asset of another length is another asset.
    Server server{kAsset, {{}}};
    Net::Asset asset{kUrl, kAsset.size() + 1};
    CHECK(fetch(server, asset, 0, 10).outcome == Net::Outcome::Refused);
}

TEST(net, a_server_without_ranges_gives_the_whole_alone)
{
    Server server{kAsset, {{.status = 200, .breaks = 9}, {.status = 200}}};
    Net::Asset asset{kUrl, kAsset.size()};
    CHECK(fetch(server, asset, 0, ~0ull).bytes == kAsset);
    CHECK(fetch(server, asset, 5, 20).outcome == Net::Outcome::NoRanges);
}

TEST(net, a_signed_address_that_expired_is_asked_for_again)
{
    Server server{kAsset, {{.breaks = 5, .url = "https://storage.example.com/signed"}, {.status = 403}, {}}};
    Net::Asset asset{kUrl};
    CHECK(fetch(server, asset, 0, 20).bytes == kAsset.substr(0, 20));
    CHECK(server.requests.size() == 3 && server.requests[1].url == "https://storage.example.com/signed" &&
        server.requests[2].url == kUrl);
    server.turns = {{.status = 404}};
    Net::Asset missing{kUrl};
    CHECK(fetch(server, missing, 0, 20).outcome == Net::Outcome::NotFound);
}

TEST(net, a_stopped_transfer_asks_for_nothing)
{
    Server server{kAsset, {{}}};
    Net::Asset asset{kUrl};
    std::stop_source stop;
    stop.request_stop();
    CHECK(fetch(server, asset, 0, 20, stop.get_token()).outcome == Net::Outcome::Cancelled && server.requests.empty());
}

TEST(net, the_client_refuses_before_it_sends)
{
    Server server{kAsset, {{.status = 200}}};
    Net::ClientOptions options;
    options.allow = [](const Net::Url& url) { return url.host == "example.com"; };
    Net::Client client = client_of(server, std::move(options));
    Net::Answer answer;
    CHECK(Net::Exchange(client, {.url = "https://other.com/"}, 100, answer) == Net::Failure::Address);
    CHECK(Net::Exchange(client, {.url = "https://user@example.com/"}, 100, answer) == Net::Failure::Address);
    CHECK(Net::Exchange(client, {.url = kUrl, .headers = {{"A", "b\r\nC: d"}}}, 100, answer) == Net::Failure::Request);
    CHECK(server.requests.empty());
    CHECK(Net::Exchange(client, {.url = kUrl}, 100, answer) == Net::Failure::None && answer.body == kAsset);
    CHECK(Net::Exchange(client, {.url = kUrl}, 10, answer) == Net::Failure::TooLarge && answer.body.empty());
}

TEST(net, a_sign_of_life_is_told_at_once)
{
    Server server{kAsset, {{.status = 200}, {.status = 500}, {.status = 0}}};
    Net::Client client = client_of(server);
    Net::Answer answer;
    unsigned heard = 0;
    const auto hear = [&heard] { ++heard; };
    CHECK(Net::Exchange(client, {.url = kUrl}, 100, answer, {}, hear) == Net::Failure::None && heard > 2);
    heard = 0;
    CHECK(Net::Exchange(client, {.url = kUrl}, 100, answer, {}, hear) == Net::Failure::None && answer.status == 500 && heard);
    heard = 0;
    CHECK(Net::Exchange(client, {.url = kUrl}, 100, answer, {}, hear) == Net::Failure::Connect && !heard);
}

TEST(net, every_failure_has_words_of_its_own)
{
    std::set<std::string> words;
    for (int kind = 0; kind <= static_cast<int>(Net::Failure::Cancelled); ++kind)
        CHECK(words.insert(Net::Describe(static_cast<Net::Failure>(kind))).second, "%d", kind);
}

TEST(net, a_length_is_judged_where_a_body_follows_it)
{
    Server server{kAsset, {{.status = 200, .length = "20971520"}}};
    Net::Client client = client_of(server);
    Net::Answer answer;
    CHECK(Net::Exchange(client, {.url = kUrl, .method = "HEAD"}, 100, answer) == Net::Failure::None);
    CHECK(answer.status == 200 && answer.body.empty() && answer.headers.size() == 1 && answer.headers[0].value == "20971520");
    CHECK(Net::Exchange(client, {.url = kUrl}, 100, answer) == Net::Failure::TooLarge && answer.body.empty());
}

TEST(net, a_text_is_there_missing_or_wrong)
{
    Server server{kAsset, {{.status = 200}, {.status = 404}, {.status = 500}, {.status = 200}, {.status = 200, .breaks = 8}}};
    Net::Client client = client_of(server);
    std::string body, error;
    CHECK(Net::FetchText(client, {.url = kUrl}, 100, body, error) == Net::Fetch::Ok && body == kAsset);
    CHECK(Net::FetchText(client, {.url = kUrl}, 100, body, error) == Net::Fetch::NotFound);
    CHECK(Net::FetchText(client, {.url = kUrl}, 100, body, error) == Net::Fetch::Refused && error == "HTTP 500");
    CHECK(Net::FetchText(client, {.url = kUrl}, 10, body, error) == Net::Fetch::Refused && body.empty());
    CHECK(Net::FetchText(client, {.url = kUrl}, 100, body, error) == Net::Fetch::Failed && body.empty());
}
