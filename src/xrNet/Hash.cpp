// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "Hash.h"
#include "Encoding.h"

#include <algorithm>
#include <cstdio>
#include <memory>

#ifdef _WIN32
#include <share.h>
#endif

namespace
{
// A cancelled hash stops within a piece.
constexpr std::size_t FilePiece = 1024 * 1024;

// `bytes` of nothing is the whole file.
std::string hash_file(const std::filesystem::path& path, const std::uint64_t* bytes, const std::stop_token& cancel)
{
#ifdef _WIN32
    std::FILE* const opened = _wfsopen(path.c_str(), L"rbS", _SH_DENYWR);
#else
    std::FILE* const opened = std::fopen(path.c_str(), "rb");
#endif
    const std::unique_ptr<std::FILE, int (*)(std::FILE*)> file(opened, &std::fclose);
    if (!file)
        return {};
    std::setvbuf(file.get(), nullptr, _IONBF, 0);

    Net::Sha256 digest;
    const auto buffer = std::make_unique_for_overwrite<std::uint8_t[]>(FilePiece);
    std::uint64_t left = bytes ? *bytes : ~std::uint64_t{};
    while (left)
    {
        if (cancel.stop_requested())
            return {};
        const std::size_t want = static_cast<std::size_t>(std::min<std::uint64_t>(left, FilePiece));
        const std::size_t read = std::fread(buffer.get(), 1, want, file.get());
        digest.Append(buffer.get(), read);
        left -= read;
        if (read == want)
            continue;
        if (bytes || std::ferror(file.get()))
            return {};
        break;
    }
    return digest.Finish();
}
} // namespace

std::string Net::Sha256::Finish()
{
    Digest digest;
    return Finish(digest) ? Hex(digest) : std::string{};
}

bool Net::Hash(const void* data, std::size_t size, Digest& digest)
{
    Sha256 stream;
    stream.Append(data, size);
    return stream.Finish(digest);
}

std::string Net::HashText(const void* data, std::size_t size)
{
    Sha256 stream;
    stream.Append(data, size);
    return stream.Finish();
}

std::string Net::HashFile(const std::filesystem::path& path, const std::stop_token& cancel)
{
    return hash_file(path, nullptr, cancel);
}

std::string Net::HashFilePrefix(const std::filesystem::path& path, std::uint64_t bytes, const std::stop_token& cancel)
{
    return hash_file(path, &bytes, cancel);
}
