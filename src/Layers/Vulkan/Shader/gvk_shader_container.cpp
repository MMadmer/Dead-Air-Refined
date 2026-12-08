// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Container v2: written whole, read in one pass. Nothing of a container is trusted before it is checked: the header's
// sections must lie inside it, the checksum must match, every count must fit the bytes left, every enumeration must
// hold a value it names and every index must point inside its list.
#include "gvk_shader_container.h"
#include "gvk_spirv_reflect.h"

#include <cstring>

namespace gvk::shader
{
uint32_t ContainerChecksum(const void* bytes, size_t size, uint32_t hash)
{
    const uint8_t* p = static_cast<const uint8_t*>(bytes);
    for (size_t i = 0; i < size; ++i)
        hash = (hash ^ p[i]) * 16777619u;
    return hash;
}

uint32_t ContainerChecksum(const ContainerHeader& header, const uint8_t* container, size_t size)
{
    ContainerHeader zeroed = header;
    zeroed.checksum = 0;
    return ContainerChecksum(container + sizeof(header), size - sizeof(header), ContainerChecksum(&zeroed, sizeof(zeroed)));
}

namespace
{
class Writer
{
public:
    explicit Writer(std::vector<uint8_t>& out) : bytes(out) {}

    void Word(uint32_t value)
    {
        const size_t at = bytes.size();
        bytes.resize(at + 4);
        std::memcpy(bytes.data() + at, &value, 4);
    }
    void Text(const std::string& text)
    {
        Word(uint32_t(text.size()));
        bytes.insert(bytes.end(), text.begin(), text.end());
        Pad();
    }
    void Pad() { bytes.resize((bytes.size() + 3) & ~size_t(3), 0); }
    void Bytes(const void* data, size_t size)
    {
        const uint8_t* p = static_cast<const uint8_t*>(data);
        bytes.insert(bytes.end(), p, p + size);
    }

private:
    std::vector<uint8_t>& bytes;
};

class Cursor
{
public:
    Cursor(const uint8_t* data, size_t size) : p(data), end(data + size) {}

    bool Word(uint32_t& value)
    {
        if (size_t(end - p) < 4)
            return false;
        std::memcpy(&value, p, 4);
        p += 4;
        return true;
    }
    bool Text(std::string& text)
    {
        uint32_t length = 0;
        if (!Word(length) || length > size_t(end - p))
            return false;
        text.assign(reinterpret_cast<const char*>(p), length);
        const size_t padded = (size_t(length) + 3) & ~size_t(3);
        if (padded > size_t(end - p))
            return false;
        p += padded;
        return true;
    }
    // A count of records of at least `minWords` words each that still fit.
    bool Count(uint32_t& count, uint32_t minWords)
    {
        return Word(count) && size_t(count) * minWords * 4 <= size_t(end - p);
    }
    bool Done() const { return p == end; }

private:
    const uint8_t* p;
    const uint8_t* end;
};

constexpr uint32_t kResourceWords = 11;  // a name's length word and ten fields
constexpr uint32_t kCBufferWords = 7;
constexpr uint32_t kMemberWords = 9;
constexpr uint32_t kSignatureWords = 10;

bool ValidStage(uint32_t value) { return value <= uint32_t(Stage::Task); }
bool ValidClass(uint32_t value) { return value <= uint32_t(ResourceClass::Counter) || value == uint32_t(ResourceClass::Unknown); }
bool ValidKind(uint32_t value) { return value <= uint32_t(ResourceKind::AccelerationStructure); }
bool ValidDimension(uint32_t value) { return value <= uint32_t(Dimension::TextureCubeArray); }
bool ValidDescriptor(uint32_t value)
{
    return value == 0 || (value >= 2 && value <= 7) || value == uint32_t(Descriptor::AccelerationStructure);
}
bool ValidScalar(uint32_t value) { return value <= uint32_t(ScalarType::UInt64); }
bool ValidTypeClass(uint32_t value) { return value <= uint32_t(TypeClass::Struct); }

uint32_t Pack4(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return a | b << 8 | c << 16 | d << 24; }

void WriteSignatures(Writer& w, const std::vector<Signature>& list)
{
    w.Word(uint32_t(list.size()));
    for (const Signature& s : list)
    {
        w.Text(s.semantic);
        w.Word(s.index);
        w.Word(uint32_t(s.systemValue));
        w.Word(s.location);
        w.Word(s.locations);
        w.Word(s.components);
        w.Word(uint32_t(s.type));
        w.Word(s.builtIn);
        w.Word(s.locationWord);
        w.Word(uint32_t(s.patch) | uint32_t(s.perPrimitive) << 1);
    }
}

bool ReadSignatures(Cursor& c, std::vector<Signature>& list, size_t spirvWords)
{
    uint32_t count = 0;
    if (!c.Count(count, kSignatureWords))
        return false;
    list.resize(count);
    for (Signature& s : list)
    {
        uint32_t systemValue = 0, type = 0, flags = 0;
        if (!c.Text(s.semantic) || !c.Word(s.index) || !c.Word(systemValue) || !c.Word(s.location) ||
            !c.Word(s.locations) || !c.Word(s.components) || !c.Word(type) || !c.Word(s.builtIn) ||
            !c.Word(s.locationWord) || !c.Word(flags))
            return false;
        if (!ValidScalar(type) || flags > 3 || s.locationWord >= spirvWords || s.components > 32 || s.locations > 64)
            return false;
        s.systemValue = SystemValue(systemValue);
        s.type = ScalarType(type);
        s.patch = flags & 1;
        s.perPrimitive = flags & 2;
    }
    return true;
}
} // namespace

bool IsContainer(const void* bytes, size_t size)
{
    uint32_t head[2];
    if (!bytes || size < sizeof(head))
        return false;
    std::memcpy(head, bytes, sizeof(head));
    return head[0] == kContainerMagic && head[1] == kContainerVersion;
}

void WriteContainer(const Reflection& reflection, const uint32_t* spirv, size_t spirvWords, std::vector<uint8_t>& out)
{
    out.assign(sizeof(ContainerHeader), 0);
    Writer w(out);
    ContainerHeader header;
    header.stage = uint32_t(reflection.stage);

    header.entryOffset = uint32_t(out.size());
    header.entryBytes = uint32_t(reflection.entry.size() + 1);
    w.Bytes(reflection.entry.c_str(), reflection.entry.size() + 1);
    w.Pad();

    header.reflectionOffset = uint32_t(out.size());
    for (uint32_t c = 0; c < 3; ++c)
        w.Word(reflection.groupSize[c]);
    w.Word(reflection.pushConstantBytes);
    w.Word(uint32_t(reflection.abilities));
    w.Word(uint32_t(reflection.abilities >> 32));
    w.Word(uint32_t(reflection.sampleShading) | uint32_t(reflection.depthReplacing) << 1);
    w.Word(uint32_t(reflection.capabilities.size()));
    for (uint32_t capability : reflection.capabilities)
        w.Word(capability);
    w.Word(uint32_t(reflection.extensions.size()));
    for (const std::string& extension : reflection.extensions)
        w.Text(extension);

    w.Word(uint32_t(reflection.resources.size()));
    for (const Resource& r : reflection.resources)
    {
        w.Text(r.name);
        w.Word(Pack4(uint32_t(r.cls), uint32_t(r.kind), uint32_t(r.dimension), uint32_t(r.descriptor)));
        w.Word(uint32_t(r.sampledType));
        w.Word(r.set);
        w.Word(r.binding);
        w.Word(r.reg);
        w.Word(r.count);
        w.Word(r.stride);
        w.Word(uint32_t(r.aliasOf));
        w.Word(r.bindingWord);
        w.Word(r.setWord);
    }

    w.Word(uint32_t(reflection.cbuffers.size()));
    for (const ConstantBuffer& cb : reflection.cbuffers)
    {
        w.Text(cb.name);
        w.Word(cb.reg);
        w.Word(cb.set);
        w.Word(cb.binding);
        w.Word(cb.size);
        w.Word(cb.resource);
        w.Word(uint32_t(cb.members.size()));
        for (const Member& m : cb.members)
        {
            w.Text(m.name);
            w.Word(m.offset);
            w.Word(m.size);
            w.Word(Pack4(uint32_t(m.cls), uint32_t(m.type), 0, 0));
            w.Word(m.rows);
            w.Word(m.columns);
            w.Word(m.elements);
            w.Word(m.members);
            w.Word(uint32_t(m.parent));
        }
    }
    WriteSignatures(w, reflection.inputs);
    WriteSignatures(w, reflection.outputs);
    header.reflectionBytes = uint32_t(out.size()) - header.reflectionOffset;

    header.spirvOffset = uint32_t(out.size());
    header.spirvBytes = uint32_t(spirvWords * 4);
    w.Bytes(spirv, spirvWords * 4);

    header.totalBytes = uint32_t(out.size());
    header.checksum = ContainerChecksum(header, out.data(), out.size());
    std::memcpy(out.data(), &header, sizeof(header));
}

bool ReadContainer(const void* bytes, size_t size, ContainerView& out, std::string& error)
{
    out = {};
    const uint8_t* data = static_cast<const uint8_t*>(bytes);
    ContainerHeader header;
    if (!data || size < sizeof(header))
    {
        error = "too short for a container";
        return false;
    }
    std::memcpy(&header, data, sizeof(header));
    if (header.magic != kContainerMagic || header.version != kContainerVersion ||
        header.headerBytes != sizeof(header))
    {
        error = "not a container of this version";
        return false;
    }
    // The sections follow each other in order, aligned, inside the container.
    const uint64_t entryEnd = uint64_t(header.entryOffset) + header.entryBytes;
    const uint64_t reflectionEnd = uint64_t(header.reflectionOffset) + header.reflectionBytes;
    const uint64_t spirvEnd = uint64_t(header.spirvOffset) + header.spirvBytes;
    const bool laidOut = header.totalBytes == size && header.entryOffset == sizeof(header) && header.entryBytes &&
        ((entryEnd + 3) & ~uint64_t(3)) == header.reflectionOffset && reflectionEnd == header.spirvOffset &&
        spirvEnd == size && header.reflectionOffset % 4 == 0 && header.reflectionBytes % 4 == 0 &&
        header.spirvBytes % 4 == 0 && header.spirvBytes >= spirv::kHeaderWords * 4;
    if (!laidOut)
    {
        error = "the container's sections do not fit it";
        return false;
    }
    if (ContainerChecksum(header, data, size) != header.checksum)
    {
        error = "the container's checksum does not match";
        return false;
    }
    if (!ValidStage(header.stage) || data[entryEnd - 1] != 0)
    {
        error = "the container's header is damaged";
        return false;
    }
    const size_t spirvWords = header.spirvBytes / 4;
    // The SPIR-V's alignment is the caller's buffer's plus a multiple of 4.
    out.spirv = reinterpret_cast<const uint32_t*>(data + header.spirvOffset);
    out.spirvWords = spirvWords;
    uint32_t magic = 0;
    std::memcpy(&magic, data + header.spirvOffset, 4);
    if (magic != spirv::kMagic)
    {
        error = "the container's module is not SPIR-V";
        return false;
    }
    // The module's own entry point names the stage and the entry the header states.
    const char* entry = reinterpret_cast<const char*>(data + header.entryOffset);
    bool entryMatches = false;
    spirv::Walk(out.spirv, spirvWords, [&](const spirv::Instruction& in) {
        if (in.op != spirv::OpEntryPoint)
            return true;
        entryMatches = in.length >= 3 && spirv::StageOf(out.spirv[in.word + 1]) == Stage(header.stage) &&
            spirv::LiteralString(out.spirv, in.word + 3, in.word + in.length) == entry;
        return false;
    });
    if (!entryMatches)
    {
        error = "the container's stage or entry is not the module's";
        return false;
    }
    out.stage = Stage(header.stage);
    Reflection& r = out.reflection;
    r.stage = out.stage;
    r.entry = entry;

    Cursor c(data + header.reflectionOffset, header.reflectionBytes);
    uint32_t abilitiesLow = 0, abilitiesHigh = 0, flags = 0, count = 0;
    bool ok = c.Word(r.groupSize[0]) && c.Word(r.groupSize[1]) && c.Word(r.groupSize[2]) && c.Word(r.pushConstantBytes) &&
        c.Word(abilitiesLow) && c.Word(abilitiesHigh) && c.Word(flags) && flags <= 3 && c.Count(count, 1);
    if (ok)
    {
        r.abilities = uint64_t(abilitiesHigh) << 32 | abilitiesLow;
        r.sampleShading = flags & 1;
        r.depthReplacing = flags & 2;
        r.capabilities.resize(count);
        for (uint32_t& capability : r.capabilities)
            ok = ok && c.Word(capability);
    }
    ok = ok && c.Count(count, 1);
    if (ok)
    {
        r.extensions.resize(count);
        for (std::string& extension : r.extensions)
            ok = ok && c.Text(extension);
    }
    ok = ok && c.Count(count, kResourceWords);
    if (ok)
    {
        r.resources.resize(count);
        for (Resource& res : r.resources)
        {
            uint32_t packed = 0, sampled = 0, alias = 0;
            ok = ok && c.Text(res.name) && c.Word(packed) && c.Word(sampled) && c.Word(res.set) && c.Word(res.binding) &&
                c.Word(res.reg) && c.Word(res.count) && c.Word(res.stride) && c.Word(alias) && c.Word(res.bindingWord) &&
                c.Word(res.setWord);
            if (!ok)
                break;
            const uint32_t cls = packed & 0xFF, kind = packed >> 8 & 0xFF, dimension = packed >> 16 & 0xFF,
                           descriptor = packed >> 24;
            const int32_t aliasOf = int32_t(alias);
            ok = ValidClass(cls) && ValidKind(kind) && ValidDimension(dimension) && ValidDescriptor(descriptor) &&
                ValidScalar(sampled) && aliasOf >= -1 && aliasOf < int32_t(count) && res.bindingWord < spirvWords &&
                res.setWord < spirvWords;
            res.cls = ResourceClass(cls);
            res.kind = ResourceKind(kind);
            res.dimension = Dimension(dimension);
            res.descriptor = Descriptor(descriptor);
            res.sampledType = ScalarType(sampled);
            res.aliasOf = aliasOf;
        }
    }
    ok = ok && c.Count(count, kCBufferWords);
    if (ok)
    {
        r.cbuffers.resize(count);
        for (ConstantBuffer& cb : r.cbuffers)
        {
            uint32_t members = 0;
            ok = ok && c.Text(cb.name) && c.Word(cb.reg) && c.Word(cb.set) && c.Word(cb.binding) && c.Word(cb.size) &&
                c.Word(cb.resource) && cb.resource < r.resources.size() && c.Count(members, kMemberWords);
            if (!ok)
                break;
            cb.members.resize(members);
            for (size_t i = 0; i < cb.members.size() && ok; ++i)
            {
                Member& m = cb.members[i];
                uint32_t packed = 0, parent = 0;
                ok = c.Text(m.name) && c.Word(m.offset) && c.Word(m.size) && c.Word(packed) && c.Word(m.rows) &&
                    c.Word(m.columns) && c.Word(m.elements) && c.Word(m.members) && c.Word(parent);
                const uint32_t cls = packed & 0xFF, type = packed >> 8 & 0xFF;
                m.parent = int32_t(parent);
                ok = ok && ValidTypeClass(cls) && ValidScalar(type) && packed >> 16 == 0 && m.parent >= -1 &&
                    m.parent < int32_t(i);
                m.cls = TypeClass(cls);
                m.type = ScalarType(type);
            }
        }
    }
    ok = ok && ReadSignatures(c, r.inputs, spirvWords) && ReadSignatures(c, r.outputs, spirvWords) && c.Done();
    if (!ok)
    {
        out = {};
        error = "the container's reflection block is damaged";
        return false;
    }
    return true;
}
} // namespace gvk::shader
