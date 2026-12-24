// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "RemoteConfig.h"

#include "GameClient.h"

#include "xrNet/Crypto.h"

#include <array>
#include <mutex>
#include <span>
#include <thread>

#if __has_include("xrGame/ui/RemoteConfigSecrets.local.h")
#include "xrGame/ui/RemoteConfigSecrets.local.h"
constexpr bool HasKey = true;
#else
constexpr bool HasKey = false;
namespace RemoteConfigSecrets
{
inline void Key(u8 (&)[32]) {}
}
#endif

namespace
{
using RemoteConfig::Document;

constexpr std::array<pcstr, size_t(Document::Count)> names = { "menu", "services", "official" };
constexpr char Base[] = "https://raw.githubusercontent.com/MMadmer/Dead-Air-Refined/remote/";
constexpr size_t Limit = 1024 * 1024;

// "DARC", the format, the document, two zero bytes - the authenticated data -, then the nonce, the tag
// and the AES-256-GCM ciphertext.
constexpr size_t HeaderSize = 8;
constexpr size_t NonceSize = 12;
constexpr size_t TagSize = 16;
constexpr u8 Format = 1;

struct Slot
{
    std::string file; // as on GitHub and on the disk
    std::string text;
    u32 revision{};
    string_path cache{}; // resolved on the main thread: the file system's paths are not the worker's to read
};

struct State
{
    std::mutex lock;
    std::array<Slot, size_t(Document::Count)> slots;
    bool started{};
    std::jthread worker;
};

State& state()
{
    static State instance;
    return instance;
}

bool decrypt(std::string_view file, Document document, std::string& text)
{
    constexpr size_t Body = HeaderSize + NonceSize + TagSize;
    if (file.size() < Body || !file.starts_with("DARC") || u8(file[4]) != Format || u8(file[5]) != u8(document))
        return false;

    const std::span bytes(reinterpret_cast<const u8*>(file.data()), file.size());
    u8 key[32];
    RemoteConfigSecrets::Key(key);
    const bool opened = Net::OpenAes256Gcm(key, bytes.subspan<HeaderSize, NonceSize>(),
        bytes.subspan<HeaderSize + NonceSize, TagSize>(), bytes.first<HeaderSize>(), bytes.subspan(Body), text);
    SecureZeroMemory(key, sizeof(key));
    return opened;
}

bool read_cache(pcstr path, std::string& file)
{
    const HANDLE handle = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(handle, &size) && size.QuadPart > 0 && size.QuadPart <= LONGLONG(Limit);
    if (ok)
    {
        file.resize(size_t(size.QuadPart));
        DWORD read = 0;
        ok = ReadFile(handle, file.data(), DWORD(file.size()), &read, nullptr) && read == file.size();
    }
    CloseHandle(handle);
    return ok;
}

// through a file of its own and a rename: a crash on the way leaves the old copy whole
bool write_cache(pcstr path, const std::string& file)
{
    string_path part;
    xr_sprintf(part, "%s.part", path);
    const HANDLE handle = CreateFileA(part, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return false;
    DWORD written = 0;
    const bool ok = WriteFile(handle, file.data(), DWORD(file.size()), &written, nullptr) && written == file.size();
    CloseHandle(handle);
    return ok && MoveFileExA(part, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

void take(Document document, std::string file, std::string text)
{
    State& s = state();
    std::lock_guard guard(s.lock);
    Slot& slot = s.slots[size_t(document)];
    slot.file = std::move(file);
    slot.text = std::move(text);
    ++slot.revision;
}

void fetch_all(const std::stop_token& stop)
{
    using namespace std::chrono_literals;
    State& s = state();
    // small files: short waits
    Net::Client client = GameClient({3s, 3s, 5s, 5s});
    for (size_t i = 0; i < names.size() && !stop.stop_requested(); ++i)
    {
        const Document document = Document(i);
        const pcstr name = names[i];
        string_path cache;
        std::string file, error;
        {
            std::lock_guard guard(s.lock);
            xr_strcpy(cache, s.slots[i].cache);
        }
        switch (Net::FetchText(client, {.url = std::string(Base) + name + ".dar"}, Limit, file, error, stop))
        {
        case Net::Fetch::Ok:
        {
            {
                std::lock_guard guard(s.lock);
                if (s.slots[i].file == file)
                {
                    Msg("* [remote] %s: the kept copy is the newest", name);
                    continue;
                }
            }
            std::string text;
            if (!decrypt(file, document, text))
            {
                Msg("! [remote] %s: GitHub's copy does not open, the kept one serves", name);
                continue;
            }
            if (!write_cache(cache, file))
                Msg("! [remote] %s: could not keep the new copy", name);
            Msg("* [remote] %s: a newer copy from GitHub, %u byte(s)", name, u32(text.size()));
            take(document, std::move(file), std::move(text));
            break;
        }
        case Net::Fetch::NotFound:
            // The panel goes when the repository no longer offers it; an address stays as the last one known.
            if (document == Document::Menu)
            {
                DeleteFileA(cache);
                take(document, {}, {});
                Msg("* [remote] %s: no longer offered", name);
            }
            break;
        case Net::Fetch::Failed:
            if (!stop.stop_requested())
                Msg("~ [remote] %s: GitHub out of reach (%s), the kept copy serves", name, error.c_str());
            break;
        }
    }
}
} // namespace

void RemoteConfig::Start()
{
    State& s = state();
    if (!HasKey || s.started)
        return;
    s.started = true;

    for (size_t i = 0; i < names.size(); ++i)
    {
        Slot& slot = s.slots[i];
        string_path name;
        xr_sprintf(name, "remote\\%s.dar", names[i]);
        FS.update_path(slot.cache, "$app_data_root$", name);
        VerifyPath(slot.cache);

        std::string file, text;
        if (!read_cache(slot.cache, file))
            continue;
        if (decrypt(file, Document(i), text))
        {
            Msg("* [remote] %s: the kept copy, %u byte(s)", names[i], u32(text.size()));
            take(Document(i), std::move(file), std::move(text));
        }
        else
        {
            Msg("! [remote] %s: the kept copy does not open, dropped", names[i]);
            DeleteFileA(slot.cache);
        }
    }
    // Anything that escaped the thread would end the process: the kept copies keep serving instead.
    s.worker = std::jthread([](const std::stop_token& stop)
    {
        try
        {
            fetch_all(stop);
        }
        catch (...)
        {
        }
    });
}

void RemoteConfig::Stop() { state().worker = {}; }

u32 RemoteConfig::Revision(Document document)
{
    State& s = state();
    std::lock_guard guard(s.lock);
    return s.slots[size_t(document)].revision;
}

xr_string RemoteConfig::Text(Document document, u32* revision)
{
    State& s = state();
    std::lock_guard guard(s.lock);
    const Slot& slot = s.slots[size_t(document)];
    if (revision)
        *revision = slot.revision;
    return xr_string(slot.text);
}

xr_string RemoteConfig::Service(pcstr key)
{
    const xr_string text = Text(Document::Services);
    const size_t length = xr_strlen(key);
    const auto trim = [](std::string_view v)
    {
        while (!v.empty() && (v.front() == ' ' || v.front() == '\t'))
            v.remove_prefix(1);
        while (!v.empty() && (v.back() == ' ' || v.back() == '\t' || v.back() == '\r'))
            v.remove_suffix(1);
        return v;
    };
    size_t begin = 0;
    while (begin < text.size())
    {
        size_t end = text.find('\n', begin);
        if (end == xr_string::npos)
            end = text.size();
        std::string_view line = trim(std::string_view(text.data() + begin, end - begin));
        begin = end + 1;

        const size_t equals = line.find('=');
        if (line.empty() || line.front() == ';' || line.front() == '#' || equals == std::string_view::npos)
            continue;
        if (trim(line.substr(0, equals)) == std::string_view(key, length))
        {
            const std::string_view value = trim(line.substr(equals + 1));
            return xr_string(value.data(), value.size());
        }
    }
    return {};
}
