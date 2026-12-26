// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A permutation of a shader: a source, its entry point and the macros it is compiled with. How it is compiled and what
// names it in the caches is decided here, once, for the renderer and for GrizzlyShaders, which compiles the release's pack
// (docs/dead-air/vulkan-native/SHADERS.md, sections 4 and 6).
#pragma once

#include "gvk_shader.h"

#include "xrCommon/xr_fnv.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gvk::shader
{
// ---- the sources --------------------------------------------------------------------------------

// What the caches name a source, a module and a permutation by; `seed` goes on from an earlier part.
inline uint64_t Digest(const void* data, size_t size, uint64_t seed = xr_fnv64_start) { return xr_fnv64_bytes(data, size, seed); }

// A path under the shader folder as the caches spell it: lower case, forward slashes, no "." and no "..".
std::string SourcePath(std::string_view path);

// What a file adds to every shader that includes it.
struct SourceFile
{
    std::string path; // its SourcePath; empty for a text of its own
    uint64_t digest = 0;
    std::vector<std::string> includes; // as they are written
    std::vector<uint32_t> words;       // hashes of its identifiers, comments aside, in order
    bool names(std::string_view word) const;
};
SourceFile ScanSource(std::string_view text);

// The files of a shader folder. A file is read for its digest once and remembered until forget(); its text is not kept.
// Thread-safe when the reader is.
class Sources
{
public:
    // The text of a file by its SourcePath; false when there is none.
    using Reader = std::function<bool(const std::string& path, std::string& text)>;

    explicit Sources(Reader reader) : m_read(std::move(reader)) {}

    bool read(const std::string& path, std::string& text) const { return m_read(path, text); }
    // Null when there is no such file.
    std::shared_ptr<const SourceFile> file(const std::string& path) const;
    // The source and every file it can include, conditions aside: a name is looked for in the folder of the file that
    // includes it, then in the shader folder. What is not found is left to the compiler to report.
    std::vector<std::shared_ptr<const SourceFile>> closure(const std::string& folder, std::string_view source) const;
    // The files may have changed on the disk.
    void forget();

private:
    Reader m_read;
    mutable std::mutex m_lock;
    mutable std::unordered_map<std::string, std::shared_ptr<const SourceFile>> m_files;
};

// ---- the permutation ----------------------------------------------------------------------------

struct Definition
{
    std::string name;
    std::string value;
    bool operator==(const Definition&) const = default;
};

// What every compile of a run of the program has in common.
struct Session
{
    uint32_t model = 0x66;    // of the engine shaders: 0x60..0x66
    uint32_t waveLanes = 0;   // GRIZZLY_WAVE_LANES, 0 without wave operations
    bool plainEngine = false; // engine shaders without the wave paths (-dxc_plain)
    uint32_t flags = CompileOptimizeMore;
};

struct Permutation
{
    std::string path;        // SourcePath: "combine_1.ps", "rt/rt_ao.hlsl"
    std::string_view source; // the text of that file, or one that stands for it
    std::string entry = "main";
    std::string target;      // an engine shader's stage letters count ("ps_5_0"), a native pass's is taken whole ("cs_6_5")
    bool native = false;     // a pass of the renderer's own: HLSL 2021, includes from the folder of its file
    std::vector<Definition> defines;
};

// The entry point a source names: the shaders of the original game keep theirs of older shader models. `stage` is the
// first letter of the target.
const char* EntryPoint(char stage, std::string_view source);

// What a permutation is told from the others by: equal keys compile to the same module. A macro no file of the closure names
// cannot change what comes out, so it is left out: a setting changes the keys of the shaders that read it and of no other. A
// source names a macro by writing it whole; one put together with ## is not seen.
struct PermutationKey
{
    uint64_t name = 0;   // the entry, the target, the flags and the macros the sources read
    uint64_t source = 0; // the text of the sources, the compiler and its arguments
    uint64_t whole() const { return Digest(&source, sizeof(source), Digest(&name, sizeof(name))); }
};
using Closure = std::vector<std::shared_ptr<const SourceFile>>;
// `files`: the permutation's own source and what it includes.
PermutationKey KeyOf(const Session& session, Sources& sources, const Permutation& permutation, Closure* files = nullptr);

// What the compiler is run with for a permutation (CommandOf). tools/qa/Check-ShaderCommands.py holds the shader checks to it.
std::vector<std::wstring> PermutationCommand(const Session& session, Sources& sources, const Permutation& permutation);

// Compiles to container v2. False with the compiler's messages; warnings come with a success.
bool CompilePermutation(const Session& session, Sources& sources, const Permutation& permutation,
    std::vector<uint8_t>& container, std::string& messages);

// ---- the release's pack -------------------------------------------------------------------------

// shaders.index: the magic, the version, the count, then the entries by their keys, little endian. A module lies beside it
// in modules\<its digest>.gzv, once for all the permutations that give it.
constexpr uint32_t kPackMagic = 0x50535A47; // "GZSP"
constexpr uint32_t kPackVersion = 1;

struct PackEntry
{
    uint64_t key = 0;    // PermutationKey::whole
    uint64_t module = 0; // Digest of the container, 0 for a permutation that does not compile
};

// The file of a module under the pack's folder, "modules/0123456789abcdef.gzv".
std::string PackModule(uint64_t module);
std::vector<uint8_t> WritePackIndex(std::vector<PackEntry> entries);

class PackIndex
{
public:
    // False with `error` for a damaged file or one of another version; the index is empty then.
    bool read(const void* bytes, size_t size, std::string& error);
    const PackEntry* find(uint64_t key) const;
    size_t size() const { return m_entries.size(); }

private:
    std::vector<PackEntry> m_entries;
};
} // namespace gvk::shader
