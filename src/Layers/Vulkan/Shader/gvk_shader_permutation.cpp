// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "gvk_shader_permutation.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <utility>

namespace gvk::shader
{
namespace
{
// Beside the library's own (CompileArguments). "-I ." makes the shader folder the fallback after the including file's.
constexpr const wchar_t* kEngineArguments[] = {
    L"-Wno-conversion", L"-Wno-for-redefinition", L"-Wno-effects-syntax", L"-Wno-unknown-pragmas", L"-I", L"."};
constexpr const wchar_t* kNativeArguments[] = {L"-Wno-unknown-pragmas", L"-I", L"."};

bool WordStart(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool WordPart(char c) { return WordStart(c) || (c >= '0' && c <= '9'); }

uint32_t WordHash(std::string_view word)
{
    const uint64_t digest = Digest(word.data(), word.size());
    return uint32_t(digest ^ (digest >> 32));
}

// The name of an #include, `rest` being the line after the #; empty for any other line.
std::string_view IncludeName(std::string_view rest)
{
    constexpr std::string_view directive = "include";
    const auto skip = [&rest] { rest.remove_prefix(std::min(rest.find_first_not_of(" \t"), rest.size())); };
    skip();
    if (!rest.starts_with(directive))
        return {};
    rest.remove_prefix(directive.size());
    skip();
    if (rest.empty() || (rest[0] != '"' && rest[0] != '<'))
        return {};
    const size_t end = rest.find(rest[0] == '"' ? '"' : '>', 1);
    return end == std::string_view::npos ? std::string_view() : rest.substr(1, end - 1);
}

std::string FolderOf(const std::string& path) { return path.substr(0, path.find_last_of('/') + 1); }

// Texts one after another, none running into the next.
class Hasher
{
public:
    void text(std::string_view text)
    {
        number(text.size());
        value = Digest(text.data(), text.size(), value);
    }
    void number(uint64_t number) { value = Digest(&number, sizeof(number), value); }

    uint64_t value = kDigestSeed;
};

// All that changes the result beside the sources and what a permutation says itself.
uint64_t CompilerDigest()
{
    static const uint64_t digest = [] {
        std::string reason;
        LoadCompiler(nullptr, reason);
        Hasher hasher;
        hasher.text(CompilerVersion());
        const auto arguments = [&hasher](const wchar_t* const* list, size_t count) {
            for (size_t i = 0; i < count; ++i)
            {
                std::string text;
                for (const wchar_t* c = list[i]; *c; ++c)
                    text += char(*c);
                hasher.text(text);
            }
        };
        uint32_t count = 0;
        const wchar_t* const* library = CompileArguments(count);
        arguments(library, count);
        arguments(kEngineArguments, std::size(kEngineArguments));
        arguments(kNativeArguments, std::size(kNativeArguments));
        hasher.number(kContainerVersion);
        return hasher.value;
    }();
    return digest;
}

// "ps_5_0" of an engine shader is ps_6_6 of the session.
std::string TargetOf(const Session& session, const Permutation& permutation)
{
    if (permutation.native)
        return permutation.target;
    return permutation.target.substr(0, 2) + "_6_" + std::to_string(session.model & 0xF);
}

// The macros of a permutation with those of the session.
std::vector<Definition> DefinesOf(const Session& session, const Permutation& permutation)
{
    std::vector<Definition> defines = permutation.defines;
    defines.push_back({"GRIZZLY_DXC", "1"});
    // What has no Vulkan equivalent (pow2 tessellation partitioning) picks its nearest under it.
    defines.push_back({"GRIZZLY_VULKAN", "1"});
    // "cs_6_5" -> 65.
    const std::string target = TargetOf(session, permutation);
    std::string model;
    for (const char c : std::string_view(target).substr(std::min<size_t>(2, target.size())))
    {
        if (c >= '0' && c <= '9')
            model += c;
    }
    defines.push_back({"GRIZZLY_SM", model});
    if (session.waveLanes && (permutation.native || !session.plainEngine))
        defines.push_back({"GRIZZLY_WAVE_LANES", std::to_string(session.waveLanes)});
    if (permutation.native)
        defines.push_back({"SMAP_ARRAY", "1"});
    return defines;
}

std::string FolderOf(const Permutation& permutation)
{
    // An engine shader is named by its leaf: its includes are looked for in the shader folder itself.
    return permutation.native ? FolderOf(permutation.path) : std::string();
}

// Calls `use` with the request of a permutation, which points into what lives here.
template <typename Use>
auto WithRequest(const Session& session, Sources& sources, const Permutation& permutation, Use use)
{
    const std::vector<Definition> definitions = DefinesOf(session, permutation);
    std::vector<Define> defines;
    defines.reserve(definitions.size());
    for (const Definition& define : definitions)
        defines.push_back({define.name.c_str(), define.value.c_str()});
    const std::string target = TargetOf(session, permutation);
    const std::string name = permutation.native ? permutation.path : permutation.path.substr(FolderOf(permutation.path).size());

    CompileRequest request;
    request.source = permutation.source.data();
    request.size = permutation.source.size();
    request.name = name.c_str();
    request.entry = permutation.entry.c_str();
    request.target = target.c_str();
    request.defines = defines.data();
    request.defineCount = uint32_t(defines.size());
    request.flags = session.flags;
    request.hlsl = permutation.native ? 2021 : 0;
    request.args = permutation.native ? kNativeArguments : kEngineArguments;
    request.argCount = uint32_t(permutation.native ? std::size(kNativeArguments) : std::size(kEngineArguments));
    request.include = [](void* user, const char* file, std::string& text) {
        const std::string path = SourcePath(file);
        return !path.empty() && static_cast<Sources*>(user)->read(path, text);
    };
    request.user = &sources;
    return use(request);
}

template <typename T>
void Append(std::vector<uint8_t>& out, const T& value)
{
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(value));
}
} // namespace

uint64_t Digest(const void* data, size_t size, uint64_t seed)
{
    uint64_t digest = seed;
    for (const auto *byte = static_cast<const uint8_t*>(data), *end = byte + size; byte != end; ++byte)
        digest = (digest ^ *byte) * 0x100000001B3ull;
    return digest;
}

std::string SourcePath(std::string_view path)
{
    std::vector<std::string> parts;
    std::string part;
    for (size_t i = 0; i <= path.size(); ++i)
    {
        const char c = i < path.size() ? path[i] : '/';
        if (c != '/' && c != '\\')
        {
            part += c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
            continue;
        }
        if (part == "..")
        {
            if (!parts.empty())
                parts.pop_back();
        }
        else if (!part.empty() && part != ".")
            parts.push_back(std::move(part));
        part.clear();
    }
    std::string result;
    for (const std::string& name : parts)
    {
        if (!result.empty())
            result += '/';
        result += name;
    }
    return result;
}

bool SourceFile::names(std::string_view word) const { return std::ranges::binary_search(words, WordHash(word)); }

SourceFile ScanSource(std::string_view text)
{
    SourceFile file;
    file.digest = Digest(text.data(), text.size());
    bool lineStart = true;
    for (size_t i = 0; i < text.size();)
    {
        const char c = text[i];
        if (c == '\n')
        {
            lineStart = true;
            ++i;
        }
        else if (text.substr(i, 2) == "//")
            i = std::min(text.find('\n', i), text.size());
        else if (text.substr(i, 2) == "/*")
        {
            const size_t end = text.find("*/", i + 2);
            i = end == std::string_view::npos ? text.size() : end + 2;
        }
        else if (c == '#' && lineStart)
        {
            lineStart = false;
            const size_t end = std::min(text.find('\n', i), text.size());
            const std::string_view include = IncludeName(text.substr(i + 1, end - i - 1));
            if (!include.empty())
                file.includes.emplace_back(include);
            // The name of an include may hold what looks like a comment.
            i = include.empty() ? i + 1 : end;
        }
        else if (WordStart(c))
        {
            lineStart = false;
            size_t end = i + 1;
            while (end < text.size() && WordPart(text[end]))
                ++end;
            file.words.push_back(WordHash(text.substr(i, end - i)));
            i = end;
        }
        else if (c >= '0' && c <= '9')
        {
            // The letters of a number are no word: 1.0f, 0xFF.
            lineStart = false;
            while (i < text.size() && WordPart(text[i]))
                ++i;
        }
        else
        {
            lineStart = lineStart && (c == ' ' || c == '\t' || c == '\r');
            ++i;
        }
    }
    std::ranges::sort(file.words);
    const auto repeated = std::ranges::unique(file.words);
    file.words.erase(repeated.begin(), repeated.end());
    file.words.shrink_to_fit();
    return file;
}

std::shared_ptr<const SourceFile> Sources::file(const std::string& path) const
{
    {
        std::lock_guard lock(m_lock);
        if (const auto found = m_files.find(path); found != m_files.end())
            return found->second;
    }
    std::string text;
    std::shared_ptr<SourceFile> file;
    if (!path.empty() && m_read(path, text))
    {
        file = std::make_shared<SourceFile>(ScanSource(text));
        file->path = path;
    }
    std::lock_guard lock(m_lock);
    return m_files.try_emplace(path, std::move(file)).first->second;
}

std::vector<std::shared_ptr<const SourceFile>> Sources::closure(const std::string& folder, std::string_view source) const
{
    std::vector<std::shared_ptr<const SourceFile>> files{std::make_shared<const SourceFile>(ScanSource(source))};
    std::vector<std::string> folders{folder};
    std::vector<std::string> seen;
    for (size_t i = 0; i < files.size(); ++i)
    {
        const std::shared_ptr<const SourceFile> from = files[i];
        for (const std::string& name : from->includes)
        {
            for (std::string path : {SourcePath(folders[i] + name), SourcePath(name)})
            {
                std::shared_ptr<const SourceFile> included = file(path);
                if (!included)
                    continue;
                if (std::ranges::find(seen, path) == seen.end())
                {
                    files.push_back(std::move(included));
                    folders.push_back(FolderOf(path));
                    seen.push_back(std::move(path));
                }
                break;
            }
        }
    }
    return files;
}

void Sources::forget()
{
    std::lock_guard lock(m_lock);
    m_files.clear();
}

const char* EntryPoint(char stage, std::string_view source)
{
    static constexpr const char* kVertex[] = {"main_vs_1_1", "main_vs_2_0"};
    static constexpr const char* kPixel[] = {"main_ps_1_1", "main_ps_1_2", "main_ps_1_3", "main_ps_1_4", "main_ps_2_0"};
    const auto named = [source](const auto& entries) {
        const auto found = std::ranges::find_if(entries,
            [source](const char* entry) { return source.find(entry) != std::string_view::npos; });
        return found == std::end(entries) ? "main" : *found;
    };
    return stage == 'v' ? named(kVertex) : stage == 'p' ? named(kPixel) : "main";
}

PermutationKey KeyOf(const Session& session, Sources& sources, const Permutation& permutation)
{
    const auto closure = sources.closure(FolderOf(permutation), permutation.source);

    Hasher source;
    source.number(CompilerDigest());
    for (const auto& file : closure)
        source.number(file->digest);

    std::vector<Definition> defines = DefinesOf(session, permutation);
    std::erase_if(defines, [&closure](const Definition& define) {
        return std::ranges::none_of(closure, [&define](const auto& file) { return file->names(define.name); });
    });
    std::ranges::stable_sort(defines, {}, &Definition::name);

    Hasher name;
    name.text(permutation.entry);
    name.text(TargetOf(session, permutation));
    name.number(permutation.native);
    name.number(session.flags);
    for (const Definition& define : defines)
    {
        name.text(define.name);
        name.text(define.value);
    }
    return {name.value, source.value};
}

std::vector<std::wstring> PermutationCommand(const Session& session, Sources& sources, const Permutation& permutation)
{
    return WithRequest(session, sources, permutation, [](const CompileRequest& request) { return CommandOf(request); });
}

bool CompilePermutation(const Session& session, Sources& sources, const Permutation& permutation,
    std::vector<uint8_t>& container, std::string& messages)
{
    container.clear();
    CompileResult result;
    const bool compiled = WithRequest(session, sources, permutation,
        [&result](const CompileRequest& request) { return Compile(request, result); });
    messages = std::move(result.messages);
    if (!compiled)
        return false;
    Reflection reflection;
    std::string error;
    if (!Reflect(result.spirv.data(), result.spirv.size(), reflection, error))
    {
        messages = "error: the module's reflection: " + error;
        return false;
    }
    WriteContainer(reflection, result.spirv.data(), result.spirv.size(), container);
    return true;
}

std::string PackModule(uint64_t module)
{
    char name[32];
    std::snprintf(name, sizeof(name), "modules/%016llx.gzv", static_cast<unsigned long long>(module));
    return name;
}

std::vector<uint8_t> WritePackIndex(std::vector<PackEntry> entries)
{
    std::ranges::sort(entries, {}, &PackEntry::key);
    std::vector<uint8_t> bytes;
    bytes.reserve(12 + entries.size() * 16);
    Append(bytes, kPackMagic);
    Append(bytes, kPackVersion);
    Append(bytes, uint32_t(entries.size()));
    for (const PackEntry& entry : entries)
    {
        Append(bytes, entry.key);
        Append(bytes, entry.module);
    }
    return bytes;
}

bool PackIndex::read(const void* bytes, size_t size, std::string& error)
{
    m_entries.clear();
    uint32_t head[3]{};
    if (size < sizeof(head))
    {
        error = "it is cut off";
        return false;
    }
    std::memcpy(head, bytes, sizeof(head));
    if (head[0] != kPackMagic || head[1] != kPackVersion)
    {
        error = "it is no index of version " + std::to_string(kPackVersion);
        return false;
    }
    if (size - sizeof(head) != uint64_t(head[2]) * sizeof(PackEntry))
    {
        error = "it is cut off";
        return false;
    }
    m_entries.resize(head[2]);
    if (head[2])
        std::memcpy(m_entries.data(), static_cast<const uint8_t*>(bytes) + sizeof(head), size - sizeof(head));
    if (!std::ranges::is_sorted(m_entries, {}, &PackEntry::key))
    {
        m_entries.clear();
        error = "its entries are out of order";
        return false;
    }
    return true;
}

const PackEntry* PackIndex::find(uint64_t key) const
{
    const auto found = std::ranges::lower_bound(m_entries, key, {}, &PackEntry::key);
    return found != m_entries.end() && found->key == key ? &*found : nullptr;
}
} // namespace gvk::shader
