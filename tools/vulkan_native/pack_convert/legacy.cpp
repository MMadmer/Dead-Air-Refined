// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The files of the present pack: the cache file around an object, the first container and the layer's renumbering of
// its SPIR-V. The renumbering is vk_spirv.cpp's PrepareSpirv, binding for binding; it runs here once, offline, so the
// converted module carries the bindings the layer used to give it at run time.
#include "pack_convert.h"
#include "gvk_spirv_reflect.h"

#include <array>
#include <cstring>
#include <unordered_map>

namespace pack_convert
{
namespace
{
using namespace gvk::shader::spirv;

constexpr uint32_t kLegacyMagic = 0x565A5247; // "GRZV"
constexpr uint32_t kLegacyVersion = 1;
constexpr size_t kLegacyBindingBytes = 64;

// The layer's limits (vk_layer.h): kMaxCBs, kMaxSRVs, kMaxSamplers, kMaxUAVs.
constexpr uint32_t kSlotLimit[] = {14, 32, 16, 8, 8};
constexpr uint32_t kBase[] = {0, 16, 48, 64, 72};
constexpr uint32_t kLegacyBindingLimit = 96;
constexpr uint32_t kBindlessSet = 7;
constexpr uint8_t kClassCounter = 4;
constexpr uint8_t kClassUnknown = 0xFF;

std::array<uint32_t, 256> MakeCrcTable()
{
    std::array<uint32_t, 256> table{};
    for (uint32_t i = 0; i < 256; ++i)
    {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k)
            c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        table[i] = c;
    }
    return table;
}

uint32_t Read32(const uint8_t* p)
{
    uint32_t value;
    std::memcpy(&value, p, 4);
    return value;
}
} // namespace

uint32_t Crc32(const void* data, size_t size, uint32_t crc)
{
    static const std::array<uint32_t, 256> table = MakeCrcTable();
    const uint8_t* p = static_cast<const uint8_t*>(data);
    crc = ~crc;
    for (size_t i = 0; i < size; ++i)
        crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

bool ReadCacheFile(const std::vector<uint8_t>& bytes, CacheFile& out, std::string& error)
{
    if (bytes.size() < 20 || Read32(bytes.data()) != kCacheMagic)
    {
        error = "not a cache file";
        return false;
    }
    out.sourceCrc = Read32(bytes.data() + 4);
    const uint64_t objectSize = Read32(bytes.data() + 8);
    const uint64_t reflectionSize = Read32(bytes.data() + 12);
    const uint32_t crc = Read32(bytes.data() + 16);
    if (20 + objectSize + reflectionSize > bytes.size())
    {
        error = "the cache file is truncated";
        return false;
    }
    if (Crc32(bytes.data() + 20, size_t(objectSize + reflectionSize)) != crc)
    {
        error = "the cache file's crc does not match";
        return false;
    }
    out.object.assign(bytes.begin() + 20, bytes.begin() + 20 + ptrdiff_t(objectSize));
    out.reflection.assign(bytes.begin() + 20 + ptrdiff_t(objectSize),
        bytes.begin() + 20 + ptrdiff_t(objectSize + reflectionSize));
    return true;
}

void WriteCacheFile(uint32_t sourceCrc, const std::vector<uint8_t>& object, std::vector<uint8_t>& out)
{
    const uint32_t header[5] = {kCacheMagic, sourceCrc, uint32_t(object.size()), 0, Crc32(object.data(), object.size())};
    out.resize(sizeof(header) + object.size());
    std::memcpy(out.data(), header, sizeof(header));
    std::memcpy(out.data() + sizeof(header), object.data(), object.size());
}

bool ReadLegacyContainer(const std::vector<uint8_t>& object, LegacyContainer& out, std::string& error)
{
    if (object.size() < 20 || Read32(object.data()) != kLegacyMagic || Read32(object.data() + 4) != kLegacyVersion)
    {
        error = "not a first container";
        return false;
    }
    const uint64_t dxilSize = Read32(object.data() + 8);
    const uint64_t spirvSize = Read32(object.data() + 12);
    const uint64_t bindingCount = Read32(object.data() + 16);
    const uint64_t dxilPadded = (dxilSize + 3) & ~uint64_t(3);
    if (20 + dxilPadded + spirvSize + bindingCount * kLegacyBindingBytes > object.size() || spirvSize % 4 || !spirvSize)
    {
        error = "the first container is damaged";
        return false;
    }
    const uint8_t* p = object.data() + 20;
    out.dxil.assign(p, p + dxilSize);
    p += dxilPadded;
    out.spirv.resize(size_t(spirvSize / 4));
    std::memcpy(out.spirv.data(), p, size_t(spirvSize));
    p += spirvSize;
    out.table.resize(size_t(bindingCount));
    for (LegacyBinding& b : out.table)
    {
        const char* name = reinterpret_cast<const char*>(p);
        b.name.assign(name, strnlen(name, 58));
        b.cls = p[58];
        b.count = p[59];
        std::memcpy(&b.reg, p + 60, 2);
        p += kLegacyBindingBytes;
    }
    return true;
}

bool Renumber(std::vector<uint32_t>& spirv, const std::vector<LegacyBinding>& table, std::vector<std::string>& unbound,
    std::string& error)
{
    const uint32_t* w = spirv.data();
    const size_t n = spirv.size();
    if (n < kHeaderWords || w[0] != kMagic)
    {
        error = "not SPIR-V";
        return false;
    }
    struct Dec
    {
        uint32_t setWord = 0, bindingWord = 0;
        bool block = false, bufferBlock = false;
    };
    struct Variable
    {
        uint32_t id, type, storage;
    };
    std::unordered_map<uint32_t, std::string> names;
    std::unordered_map<uint32_t, Dec> decorations;
    std::unordered_map<uint32_t, Instruction> types;
    std::unordered_map<uint32_t, uint32_t> constants;
    std::vector<Variable> variables;
    const bool walked = Walk(w, n, [&](const Instruction& in) {
        const size_t i = in.word;
        switch (in.op)
        {
        case OpName:
            if (in.length >= 3)
                names[w[i + 1]] = LiteralString(w, i + 2, i + in.length);
            break;
        case OpDecorate:
            if (in.length >= 3)
            {
                Dec& d = decorations[w[i + 1]];
                if (w[i + 2] == DecDescriptorSet && in.length >= 4)
                    d.setWord = uint32_t(i + 3);
                else if (w[i + 2] == DecBinding && in.length >= 4)
                    d.bindingWord = uint32_t(i + 3);
                else if (w[i + 2] == DecBlock)
                    d.block = true;
                else if (w[i + 2] == DecBufferBlock)
                    d.bufferBlock = true;
            }
            break;
        case OpTypeImage:
        case OpTypeSampler:
        case OpTypeSampledImage:
        case OpTypeArray:
        case OpTypeRuntimeArray:
        case OpTypeStruct:
        case OpTypePointer:
        case OpTypeAccelerationStructureKHR:
            if (in.length >= 2)
                types[w[i + 1]] = in;
            break;
        case OpConstant:
            if (in.length >= 4)
                constants[w[i + 2]] = w[i + 3];
            break;
        case OpVariable:
            if (in.length >= 4)
                variables.push_back({w[i + 2], w[i + 1], w[i + 3]});
            break;
        default: break;
        }
        return true;
    });
    if (!walked)
    {
        error = "malformed SPIR-V";
        return false;
    }
    auto typeOf = [&](uint32_t id) -> const Instruction* {
        const auto it = types.find(id);
        return it == types.end() ? nullptr : &it->second;
    };
    auto lookup = [&](const std::string& name, uint8_t& cls, uint32_t& reg) {
        for (const LegacyBinding& b : table)
        {
            if (name == b.name)
            {
                cls = b.cls;
                reg = b.reg;
                return true;
            }
        }
        return false;
    };

    uint32_t unknownBinding = kLegacyBindingLimit;
    struct Placed
    {
        uint32_t binding;
        bool storage;
        uint8_t cls;
        uint32_t reg, count;
    };
    std::vector<Placed> placed;
    for (const Variable& v : variables)
    {
        const Instruction* pointer = typeOf(v.type);
        if (!pointer || pointer->op != OpTypePointer || pointer->length < 4)
            continue;
        const uint32_t storage = w[pointer->word + 2];
        uint32_t pointee = w[pointer->word + 3];
        if (storage != ScUniformConstant && storage != ScUniform && storage != ScStorageBuffer)
            continue;
        const auto decIt = decorations.find(v.id);
        if (decIt == decorations.end() || !decIt->second.bindingWord)
            continue;
        const Dec dec = decIt->second;
        if (dec.setWord && w[dec.setWord] == kBindlessSet)
            continue;
        uint32_t arrayCount = 1;
        if (const Instruction* t = typeOf(pointee); t && t->op == OpTypeArray)
        {
            const auto c = constants.find(w[t->word + 3]);
            arrayCount = c != constants.end() ? c->second : 1;
            pointee = w[t->word + 2];
        }
        else if (t && t->op == OpTypeRuntimeArray)
        {
            error = "an unbounded resource array outside the bindless set";
            return false;
        }
        const Instruction* t = typeOf(pointee);
        if (!t)
            continue;
        bool storageBuffer = false;
        switch (t->op)
        {
        case OpTypeSampler:
        case OpTypeImage:
        case OpTypeAccelerationStructureKHR: break;
        case OpTypeSampledImage: error = "a combined image sampler"; return false;
        case OpTypeStruct:
        {
            const auto sd = decorations.find(pointee);
            const bool block = sd != decorations.end() && sd->second.block;
            const bool bufferBlock = sd != decorations.end() && sd->second.bufferBlock;
            if (storage == ScUniform && block)
                break;
            if (storage == ScStorageBuffer || (storage == ScUniform && bufferBlock))
            {
                storageBuffer = true;
                break;
            }
            continue;
        }
        default: continue;
        }

        const auto nameIt = names.find(v.id);
        const std::string name = nameIt != names.end() ? nameIt->second : std::string();
        uint8_t cls = kClassUnknown;
        uint32_t reg = 0;
        constexpr char kCounterPrefix[] = "counter.var.";
        if (name.rfind(kCounterPrefix, 0) == 0)
        {
            if (lookup(name.substr(sizeof(kCounterPrefix) - 1), cls, reg) && cls == 3)
                cls = kClassCounter;
            else
                cls = kClassUnknown;
        }
        else if (!lookup(name, cls, reg))
        {
            // A byte address buffer seen as an array of uint4 (da_raw_buffer.h): the register of the buffer.
            constexpr char kSuffix[] = "_v4";
            constexpr size_t kSuffixLength = sizeof(kSuffix) - 1;
            const bool alias = storageBuffer && name.size() > kSuffixLength &&
                !name.compare(name.size() - kSuffixLength, kSuffixLength, kSuffix);
            if (!alias || !lookup(name.substr(0, name.size() - kSuffixLength), cls, reg))
                cls = kClassUnknown;
        }
        uint32_t binding;
        if (cls == kClassUnknown || cls > kClassCounter || reg + arrayCount > kSlotLimit[cls])
        {
            unbound.push_back(name);
            cls = kClassUnknown;
            binding = unknownBinding++;
            reg = 0;
        }
        else
            binding = kBase[cls] + reg;
        if (binding > 255)
        {
            error = "too many unbound resources";
            return false;
        }
        for (const Placed& p : placed)
        {
            // Two views of one storage buffer (da_raw_buffer.h) are one descriptor; anything else is refused.
            if (p.binding == binding &&
                (!p.storage || !storageBuffer || p.cls != cls || p.reg != reg || p.count != arrayCount))
            {
                error = "two resources share a register";
                return false;
            }
        }
        placed.push_back({binding, storageBuffer, cls, reg, arrayCount});
        spirv[dec.bindingWord] = binding;
    }
    return true;
}
} // namespace pack_convert
