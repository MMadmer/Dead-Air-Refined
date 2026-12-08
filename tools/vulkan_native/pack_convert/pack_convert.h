// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// pack_convert: the shader pack of the Vulkan renderer from the first container (a DXIL twin, SPIR-V and a register
// table) to container v2 (docs/dead-air/vulkan-native/SHADERS.md), without compiling, and the proof that the
// reflection of the stored SPIR-V says what the DXIL twin's reflection said.
#pragma once

#include "gvk_shader.h"

#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace pack_convert
{
// A path from UTF-8 text.
inline std::filesystem::path Utf8Path(const std::string& text)
{
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

// ---- the cache file and the first container (src/Layers/xrRenderPC_R4/da_dxc.cpp, src/Layers/xrRenderVK) ----

// u32 'DXL1', u32 source crc, u32 object size, u32 reflection size, u32 crc32(object + reflection), object, reflection.
struct CacheFile
{
    uint32_t sourceCrc = 0;
    std::vector<uint8_t> object;
    std::vector<uint8_t> reflection;
};
constexpr uint32_t kCacheMagic = 0x314C5844; // "DXL1"
bool ReadCacheFile(const std::vector<uint8_t>& bytes, CacheFile& out, std::string& error);
void WriteCacheFile(uint32_t sourceCrc, const std::vector<uint8_t>& object, std::vector<uint8_t>& out);
uint32_t Crc32(const void* data, size_t size, uint32_t crc = 0);

// The register table of the first container: the DXIL reflection's register of every resource of space 0.
struct LegacyBinding
{
    std::string name;
    uint8_t cls = 0; // 0 CB, 1 SRV, 2 sampler, 3 UAV
    uint8_t count = 1;
    uint16_t reg = 0;
};
struct LegacyContainer
{
    std::vector<uint8_t> dxil;
    std::vector<uint32_t> spirv;
    std::vector<LegacyBinding> table;
};
bool ReadLegacyContainer(const std::vector<uint8_t>& object, LegacyContainer& out, std::string& error);

// The bindings the layer gave the module when it created the shader (vk_spirv.cpp, PrepareSpirv): class base plus
// the table's register, counters above the UAVs, a resource the table lacks from 96 up. The descriptor sets stay
// as DXC wrote them. `unbound` receives the names of the resources without a register.
bool Renumber(std::vector<uint32_t>& spirv, const std::vector<LegacyBinding>& table, std::vector<std::string>& unbound,
    std::string& error);

// ---- the DXIL twin ----

// The reflection of the DXIL twin through DXC's reflection interface, in the library's terms. One per thread.
class TwinReflector
{
public:
    TwinReflector();
    ~TwinReflector();
    TwinReflector(const TwinReflector&) = delete;
    TwinReflector& operator=(const TwinReflector&) = delete;
    bool Reflect(const std::vector<uint8_t>& blob, gvk::shader::Stage stage, gvk::shader::Reflection& out,
        std::string& error);
    // The input elements of the last reflected shader whose read mask is empty ("TEXCOORD3", "NORMAL#patch4"): DXIL
    // keeps them in the signature, the SPIR-V module drops them.
    const std::set<std::string>& Unread() const { return unread; }

private:
    void* utils = nullptr; // IDxcUtils
    std::set<std::string> unread;
};
// Loads dxcompiler.dll from `folder` for the twin's reflection (and the library's compiles).
bool LoadDxc(const std::wstring& folder, std::string& reason);

// ---- the comparison ----

struct Difference
{
    std::string kind;   // the class of the difference
    std::string detail; // what differs, by name
    bool explained = false; // a property of the old path (SHADERS.md, "Differences from the DXIL twin")
};
// `unread` names the twin's inputs the shader never reads (TwinReflector::Unread); their absence is a class of its own.
void Compare(const gvk::shader::Reflection& spirv, const gvk::shader::Reflection& dxil, std::vector<Difference>& out,
    const std::set<std::string>* unread = nullptr);
// True when two reflections are the same in every field (a container's round trip).
bool SameReflection(const gvk::shader::Reflection& a, const gvk::shader::Reflection& b);

const char* StageName(gvk::shader::Stage stage);
const char* KindName(gvk::shader::ResourceKind kind);

// ---- the compiler proof ----

// Compiles shaders of `root` (HLSL of the game: shaders/r3 with its includes) three ways - DXIL, SPIR-V with the
// arguments of the first container and the layer's renumbering, SPIR-V with the library's Compile - and compares the
// bindings. The listed cases, or with `all` every source of a stage under the root that the proof's macros compile.
// Returns the number of shaders whose bindings differ or that failed; prints a line per shader (with `all`, per
// differing shader).
int ProveCompile(const std::string& root, bool all);
} // namespace pack_convert
