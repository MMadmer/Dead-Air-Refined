// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Compiles one compute shader of the FSR SDK to SPIR-V in every permutation and writes the headers its sources include:
// <name>_permutations.h and the same with _wave64, _16bit and _wave64_16bit. This is the work of AMD's FidelityFX_SC,
// which the SDK does not carry; the modules are compressed as it does (ffx_blob_compression.h).
//
//   ffx_shader_blobs <shader.hlsl> <output directory> [-I<directory>] [-D<name>=<value>] [-P<option of 0 and 1>]...
#include "../source/api/internal/ffx_blob_compression.h"

#include <dxcapi.h>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace
{
constexpr uint32_t kSamplerShift = 320; // SAMPLER_BINDING_SHIFT of ffx_vk.cpp

// The arguments that make a binding of Vulkan out of a register. The other classes only have to stay apart.
const wchar_t* const kSpirvArguments[] = {
    L"-spirv", L"-fspv-target-env=vulkan1.3", L"-fvk-use-dx-layout", L"-fspv-use-unknown-image-format",
    L"-fvk-t-shift", L"0", L"0",
    L"-fvk-u-shift", L"128", L"0",
    L"-fvk-b-shift", L"256", L"0",
    L"-fvk-s-shift", L"320", L"0",
};

struct Variant
{
    std::string_view suffix;
    std::vector<std::wstring> arguments;
};

const std::array kVariants{
    Variant{"", {L"-T", L"cs_6_2", L"-DFFX_HLSL_SM=62", L"-DFFX_HALF=0"}},
    Variant{"_wave64", {L"-T", L"cs_6_6", L"-DFFX_HLSL_SM=66", L"-DFFX_HALF=0", L"-DFFX_PREFER_WAVE64=[WaveSize(64)]"}},
    Variant{"_16bit", {L"-T", L"cs_6_2", L"-DFFX_HLSL_SM=62", L"-DFFX_HALF=1", L"-enable-16bit-types"}},
    Variant{"_wave64_16bit", {L"-T", L"cs_6_6", L"-DFFX_HLSL_SM=66", L"-DFFX_HALF=1", L"-enable-16bit-types",
        L"-DFFX_PREFER_WAVE64=[WaveSize(64)]"}},
};

// The kinds of a resource, in the names of ffx_internal_types.h (POPULATE_SHADER_BLOB_FFX).
enum Kind
{
    ConstantBuffer,
    SrvTexture,
    UavTexture,
    SrvBuffer,
    UavBuffer,
    Sampler,
    AccelerationStructure,
    KindCount
};

struct KindNames
{
    std::string_view number, prefix;
};

constexpr KindNames kKinds[KindCount] = {
    {"numConstantBuffers", "constantBuffer"},
    {"numSRVTextures", "srvTexture"},
    {"numUAVTextures", "uavTexture"},
    {"numSRVBuffers", "srvBuffer"},
    {"numUAVBuffers", "uavBuffer"},
    {"numSamplers", "sampler"},
    {"numRTAccelerationStructures", "rtAccelerationStructure"},
};

struct Resource
{
    std::string name;
    uint32_t binding = 0, count = 1, space = 0;
};

using Resources = std::array<std::vector<Resource>, KindCount>;

// What the module says of its resources, read by the numbers of the SPIR-V specification.
Resources Reflect(const std::vector<uint32_t>& module)
{
    enum : uint32_t
    {
        OpName = 5, OpTypeImage = 25, OpTypeSampler = 26, OpTypeArray = 28, OpTypeStruct = 30, OpTypePointer = 32,
        OpConstant = 43, OpVariable = 59, OpDecorate = 71, OpMemberDecorate = 72,
        OpTypeAccelerationStructure = 5341,

        DecorationNonWritable = 24, DecorationBinding = 33, DecorationDescriptorSet = 34,
        StorageUniformConstant = 0, StorageUniform = 2, StorageStorageBuffer = 12,
        ImageDimBuffer = 5, ImageForStorage = 2,
    };
    struct Id
    {
        std::string name;
        const uint32_t* instruction = nullptr;
        uint32_t binding = ~0u, set = 0;
        bool readOnly = false;
    };
    if (module.size() < 5 || module[0] != 0x07230203)
        throw std::runtime_error("the compiler made no SPIR-V module");

    std::vector<Id> ids(module[3]);
    std::vector<const uint32_t*> variables;
    for (size_t at = 5; at < module.size(); at += module[at] >> 16)
    {
        const uint32_t* const words = &module[at];
        switch (words[0] & 0xffff)
        {
        case OpName: ids[words[1]].name = reinterpret_cast<const char*>(words + 2); break;
        case OpDecorate:
            if (words[2] == DecorationBinding)
                ids[words[1]].binding = words[3];
            else if (words[2] == DecorationDescriptorSet)
                ids[words[1]].set = words[3];
            break;
        case OpMemberDecorate:
            if (words[3] == DecorationNonWritable)
                ids[words[1]].readOnly = true;
            break;
        case OpTypeImage:
        case OpTypeSampler:
        case OpTypeArray:
        case OpTypeStruct:
        case OpTypePointer:
        case OpTypeAccelerationStructure: ids[words[1]].instruction = words; break;
        case OpConstant: ids[words[2]].instruction = words; break;
        case OpVariable: variables.push_back(words); break;
        default: break;
        }
    }

    Resources resources;
    for (const uint32_t* variable : variables)
    {
        const uint32_t storage = variable[3];
        if (storage != StorageUniformConstant && storage != StorageUniform && storage != StorageStorageBuffer)
            continue;

        const Id& id = ids[variable[2]];
        const Id* type = &ids[ids[variable[1]].instruction[3]];
        Resource resource{id.name, id.binding, 1, id.set};
        if ((type->instruction[0] & 0xffff) == OpTypeArray)
        {
            resource.count = ids[type->instruction[3]].instruction[3];
            type = &ids[type->instruction[2]];
        }

        Kind kind = KindCount;
        switch (type->instruction[0] & 0xffff)
        {
        case OpTypeSampler: kind = Sampler; break;
        case OpTypeAccelerationStructure: kind = AccelerationStructure; break;
        case OpTypeStruct:
            kind = storage == StorageUniform ? ConstantBuffer : type->readOnly ? SrvBuffer : UavBuffer;
            break;
        case OpTypeImage:
        {
            const bool written = type->instruction[7] == ImageForStorage;
            if (type->instruction[3] == ImageDimBuffer)
                kind = written ? UavBuffer : SrvBuffer;
            else
                kind = written ? UavTexture : SrvTexture;
            break;
        }
        default: break;
        }
        if (kind == KindCount || id.binding == ~0u)
            throw std::runtime_error("a resource of an unknown kind: " + id.name);
        if (kind == Sampler)
            resource.binding -= kSamplerShift;
        resources[kind].push_back(std::move(resource));
    }
    for (std::vector<Resource>& list : resources)
        std::ranges::sort(list, {}, &Resource::binding);
    return resources;
}

template <class T>
class Com
{
public:
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com()
    {
        if (pointer)
            pointer->Release();
    }
    T* operator->() const { return pointer; }
    T** operator&() { return &pointer; }
    T* get() const { return pointer; }
    explicit operator bool() const { return pointer; }

private:
    T* pointer = nullptr;
};

void Check(const HRESULT result, const char* what)
{
    if (FAILED(result))
        throw std::runtime_error(std::format("{}: 0x{:08x}", what, uint32_t(result)));
}

class Compiler
{
public:
    Compiler()
    {
        Check(DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&utils)), "DxcUtils");
        Check(DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler)), "DxcCompiler");
        Check(utils->CreateDefaultIncludeHandler(&includes), "the include handler");
    }

    std::vector<uint8_t> run(const std::string& source, const std::vector<std::wstring>& arguments, const DXC_OUT_KIND output)
    {
        std::vector<const wchar_t*> pointers;
        for (const std::wstring& argument : arguments)
            pointers.push_back(argument.c_str());

        const DxcBuffer buffer{source.data(), source.size(), DXC_CP_UTF8};
        Com<IDxcResult> result;
        Check(compiler->Compile(&buffer, pointers.data(), uint32_t(pointers.size()), includes.get(), IID_PPV_ARGS(&result)),
            "the call of the compiler");

        HRESULT status = E_FAIL;
        Check(result->GetStatus(&status), "the compiler's status");
        if (FAILED(status))
        {
            Com<IDxcBlobUtf8> errors;
            Check(result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr), "the compiler's errors");
            throw std::runtime_error(errors ? errors->GetStringPointer() : "the compiler gave no reason");
        }
        Com<IDxcBlob> blob;
        Check(result->GetOutput(output, IID_PPV_ARGS(&blob), nullptr), "the compiler's output");
        const auto* const data = static_cast<const uint8_t*>(blob->GetBufferPointer());
        return {data, data + blob->GetBufferSize()};
    }

private:
    Com<IDxcUtils> utils;
    Com<IDxcCompiler3> compiler;
    Com<IDxcIncludeHandler> includes;
};

template <class T, class Text>
std::string List(const std::vector<T>& items, Text&& text)
{
    std::string list;
    for (const T& item : items)
        list += std::format("{}{}", list.empty() ? "" : ", ", text(item));
    return list;
}

std::vector<uint8_t> Compress(const std::vector<uint32_t>& module)
{
    const auto size = uint32_t(module.size() * sizeof(uint32_t));
    const FfxBlobCompressHeader header{FFX_BLOB_COMPRESS_MAGIC, size};
    uLongf packed = compressBound(size);
    std::vector<uint8_t> blob(sizeof(header) + packed);
    std::memcpy(blob.data(), &header, sizeof(header));
    const auto* const bytes = reinterpret_cast<const Bytef*>(module.data());
    if (compress2(blob.data() + sizeof(header), &packed, bytes, size, Z_BEST_COMPRESSION) != Z_OK)
        throw std::runtime_error("a module cannot be compressed");
    blob.resize(sizeof(header) + packed);
    return blob;
}

// One header: the modules without repeats, the options as a key of bits, and the table from the key to a module.
std::string Header(const std::string& name, const std::vector<std::string>& options,
    const std::vector<std::vector<uint32_t>>& modules, const std::vector<size_t>& table)
{
    std::string text = "// Written by ffx_shader_blobs (Externals/fidelityfx-sdk/port).\n#pragma once\n#include <stdint.h>\n\n";
    std::string information;
    for (size_t index = 0; index < modules.size(); ++index)
    {
        const std::vector<uint8_t> blob = Compress(modules[index]);
        const std::string own = std::format("g_{}_{}", name, index);
        text += std::format("static const unsigned char {}_data[] = {{\n", own);
        for (size_t at = 0; at < blob.size(); ++at)
            text += std::format("{},{}", blob[at], at % 32 == 31 ? "\n" : "");
        text += "\n};\n";
        information += std::format("    {{sizeof({0}_data), {0}_data, \"CS\"", own);

        const Resources resources = Reflect(modules[index]);
        for (size_t kind = 0; kind < KindCount; ++kind)
        {
            const std::vector<Resource>& list = resources[kind];
            information += std::format(", {}", list.size());
            if (list.empty())
            {
                information += ", nullptr, nullptr, nullptr, nullptr";
                continue;
            }
            const std::string prefix = std::format("{}_{}", own, kKinds[kind].prefix);
            text += std::format("static const char* {}Names[] = {{{}}};\n", prefix,
                List(list, [](const Resource& one) { return std::format("\"{}\"", one.name); }));
            text += std::format("static const uint32_t {}Bindings[] = {{{}}};\n", prefix,
                List(list, [](const Resource& one) { return std::to_string(one.binding); }));
            text += std::format("static const uint32_t {}Counts[] = {{{}}};\n", prefix,
                List(list, [](const Resource& one) { return std::to_string(one.count); }));
            text += std::format("static const uint32_t {}Spaces[] = {{{}}};\n", prefix,
                List(list, [](const Resource& one) { return std::to_string(one.space); }));
            information += std::format(", {0}Names, {0}Bindings, {0}Counts, {0}Spaces", prefix);
        }
        information += "},\n";
    }

    text += std::format("\ntypedef union {}_PermutationKey {{\n    struct {{\n", name);
    for (const std::string& option : options)
        text += std::format("        uint32_t {} : 1;\n", option);
    text += std::format("    }};\n    uint32_t index;\n}} {}_PermutationKey;\n\n", name);

    text += std::format("typedef struct {}_PermutationInfo {{\n", name);
    text += "    const uint32_t blobSize;\n    const unsigned char* blobData;\n    const char* entryName;\n";
    for (const KindNames& kind : kKinds)
    {
        text += std::format("    const uint32_t {0};\n    const char** {1}Names;\n    const uint32_t* {1}Bindings;\n"
            "    const uint32_t* {1}Counts;\n    const uint32_t* {1}Spaces;\n", kind.number, kind.prefix);
    }
    text += std::format("}} {}_PermutationInfo;\n\n", name);
    text += std::format("static const uint32_t g_{}_IndirectionTable[] = {{{}}};\n\n", name,
        List(table, [](const size_t index) { return std::to_string(index); }));
    text += std::format("static const {0}_PermutationInfo g_{0}_PermutationInfo[] = {{\n{1}}};\n", name, information);
    return text;
}

std::string ReadFile(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("cannot read " + path.string());
    return {std::istreambuf_iterator(file), {}};
}

void Run(const std::filesystem::path& shader, const std::filesystem::path& directory,
    const std::vector<std::wstring>& given, const std::vector<std::string>& options)
{
    const std::string source = ReadFile(shader);
    Compiler compiler;
    for (const Variant& variant : kVariants)
    {
        std::vector<std::vector<uint32_t>> modules;
        std::vector<size_t> table;
        std::map<std::vector<uint8_t>, size_t> known; // by the text the preprocessor leaves
        for (uint32_t key = 0; key < 1u << options.size(); ++key)
        {
            std::vector<std::wstring> arguments{shader.wstring(), L"-E", L"CS"};
            arguments.append_range(given);
            arguments.append_range(variant.arguments);
            for (size_t bit = 0; bit < options.size(); ++bit)
                arguments.push_back(std::format(L"-D{}={}", std::wstring(options[bit].begin(), options[bit].end()), key >> bit & 1));

            arguments.push_back(L"-P");
            const auto [place, added] = known.try_emplace(compiler.run(source, arguments, DXC_OUT_HLSL), modules.size());
            if (added)
            {
                arguments.pop_back();
                arguments.append_range(kSpirvArguments);
                const std::vector<uint8_t> bytes = compiler.run(source, arguments, DXC_OUT_OBJECT);
                std::vector<uint32_t>& module = modules.emplace_back(bytes.size() / sizeof(uint32_t));
                std::ranges::copy(bytes, reinterpret_cast<uint8_t*>(module.data()));
            }
            table.push_back(place->second);
        }

        const std::string name = shader.stem().string() + std::string(variant.suffix);
        std::ofstream file(directory / (name + "_permutations.h"), std::ios::binary);
        file << Header(name, options, modules, table);
        if (!file.flush())
            throw std::runtime_error("cannot write the header of " + name);
    }
}
} // namespace

int main(const int count, const char* const* const values)
try
{
    std::vector<std::filesystem::path> paths;
    std::vector<std::wstring> arguments;
    std::vector<std::string> options;
    for (const std::string_view value : std::vector<std::string_view>(values + 1, values + count))
    {
        if (value.starts_with("-P"))
            options.emplace_back(value.substr(2));
        else if (value.starts_with('-'))
            arguments.emplace_back(value.begin(), value.end());
        else
            paths.emplace_back(value);
    }
    if (paths.size() != 2)
        throw std::runtime_error("a shader and an output directory are wanted");
    Run(paths[0], paths[1], arguments, options);
    return 0;
}
catch (const std::exception& error)
{
    std::cerr << "ffx_shader_blobs: " << error.what() << '\n';
    return 1;
}
