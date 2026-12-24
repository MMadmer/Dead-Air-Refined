// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "Skinning.h"
#include "SkeletonCustom.h"
#include "SkinVertex.h"
#include "da_temporal.h"

#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "Layers/Vulkan/Core/vk_api.h"
#include "Layers/Vulkan/Deferred/da_dxc.h"
#include "xrCore/Threading/ScopeLock.hpp"

namespace xray::render
{
namespace
{
constexpr u32 kNone = u32(-1);
// A mesh's indices are sixteen bits wide, so the largest part fills half a chunk.
constexpr u32 kChunkVertices = 128u << 10;
constexpr u32 kMaxChunks = 32;
constexpr u32 kIdleFrames = 120; // a chunk nobody used for as long is given back
constexpr u32 kGroupVertices = 64; // da_skinning.hlsl numthreads

struct Chunk
{
    gvk::Buffer* vertices{};
    gvk::Buffer* history{};
    gvk::UnorderedAccessView* writes[2]{};
    u32 used{};
    u32 last_frame{};
};

// A skeleton's bones as rows of g_skinning.rows, and where the last flush that needed them put them.
struct Palette
{
    u32 first_row, rows;
    u32 flush;
    u64 address;
};

struct Claim
{
    u64 source;
    u32 chunk, base, vertices;
    u32 palette, palette_previous;
};

// What da_skinning.hlsl reads of a part.
struct PartRecord
{
    u64 source, palette, palette_previous;
    u32 base, vertices, first_group, padding;
};
static_assert(sizeof(PartRecord) == 40);

struct Skinning
{
    Lock lock;
    std::atomic<bool> pending{};
    gvk::ComputeShader* shader{};
    u32 frame{kNone};
    u32 ticket{};
    u32 flush{};
    u32 chunk{}; // the one being filled
    u32 chunk_count{};
    bool full{}; // said once
    Chunk chunks[kMaxChunks];
    xr_vector<Fvector4> rows;
    xr_vector<Palette> palettes;
    xr_vector<Claim> claims;
};
Skinning g_skinning;

void release(Chunk& chunk)
{
    _RELEASE(chunk.writes[0]);
    _RELEASE(chunk.writes[1]);
    _RELEASE(chunk.vertices);
    _RELEASE(chunk.history);
    chunk = {};
}

bool create_stream(u32 stride, pcstr name, gvk::Buffer** buffer, gvk::UnorderedAccessView** write)
{
    gvk::BufferDesc desc{};
    desc.ByteWidth = kChunkVertices * stride;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_VERTEX_BUFFER | gvk::BIND_UNORDERED_ACCESS;
    desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
    if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, nullptr, buffer)))
        return false;
    (*buffer)->SetDebugName(name);
    gvk::UnorderedAccessViewDesc view{};
    view.Format = gvk::FORMAT_R32_TYPELESS;
    view.ViewDimension = gvk::UAV_DIMENSION_BUFFER;
    view.Buffer.Flags = gvk::BUFFER_UAV_FLAG_RAW;
    view.Buffer.NumElements = desc.ByteWidth / 4;
    return gvk::Succeeded(HW.pDevice->CreateUnorderedAccessView(*buffer, &view, write));
}

void begin_frame()
{
    if (g_skinning.frame == Device.dwFrame)
        return;
    g_skinning.frame = Device.dwFrame;
    g_skinning.pending.store(false, std::memory_order_relaxed);
    g_skinning.claims.clear();
    g_skinning.palettes.clear();
    g_skinning.rows.clear();
    g_skinning.chunk = 0;
    for (u32 i = 0; i < g_skinning.chunk_count; ++i)
        g_skinning.chunks[i].used = 0;
    while (g_skinning.chunk_count && g_skinning.chunks[g_skinning.chunk_count - 1].last_frame + kIdleFrames < Device.dwFrame)
        release(g_skinning.chunks[--g_skinning.chunk_count]);
}

// Room for the vertices in the chunk being filled or in the next one, a new one when all are full.
bool take_room(u32 vertices, u32& index, u32& base)
{
    if (vertices > kChunkVertices)
        return false;
    for (; g_skinning.chunk < kMaxChunks; ++g_skinning.chunk)
    {
        Chunk& chunk = g_skinning.chunks[g_skinning.chunk];
        if (g_skinning.chunk == g_skinning.chunk_count)
        {
            if (!create_stream(sizeof(SkinnedVertex), "skinned vertices", &chunk.vertices, &chunk.writes[0]) ||
                !create_stream(skinning_history_stride(), "skinned history", &chunk.history, &chunk.writes[1]))
            {
                release(chunk);
                return false;
            }
            ++g_skinning.chunk_count;
        }
        if (chunk.used + vertices > kChunkVertices)
            continue;
        index = g_skinning.chunk;
        base = chunk.used;
        // Whole groups: two parts never share one.
        chunk.used += (vertices + kGroupVertices - 1) & ~(kGroupVertices - 1);
        chunk.last_frame = Device.dwFrame;
        return true;
    }
    return false;
}

// The ticket of the skeleton's pose of this frame, its bones copied when they are not yet.
u32 pose_ticket(CKinematics& skeleton)
{
    SkinPose& pose = skeleton.skin_pose();
    const u32 frame = Device.dwFrame;
    if (const u64 stamp = pose.stamp.load(std::memory_order_relaxed); stamp && u32(stamp >> 32) == frame)
        return u32(stamp);
    const u16 count = skeleton.LL_BoneCount();
    // A skeleton posed again within the frame keeps what it moves from.
    if (pose.frame != frame)
    {
        pose.still = pose.frame + 1 != frame || pose.bones.size() != count || da_history_reset();
        pose.previous.swap(pose.bones);
        pose.palette_previous = kNone;
        pose.frame = frame;
    }
    pose.bones.resize(count);
    for (u16 id = 0; id < count; ++id)
        pose.bones[id] = skeleton.LL_GetTransform_R(id);
    if (pose.still)
        pose.previous = pose.bones;
    pose.palette = kNone;
    if (!++g_skinning.ticket)
        ++g_skinning.ticket;
    pose.stamp.store(u64(frame) << 32 | g_skinning.ticket, std::memory_order_release);
    return g_skinning.ticket;
}

u32 add_palette(const xr_vector<Fmatrix>& bones)
{
    const u32 index = u32(g_skinning.palettes.size());
    g_skinning.palettes.push_back({u32(g_skinning.rows.size()), u32(bones.size()) * 3, 0, 0});
    for (const Fmatrix& m : bones)
    {
        g_skinning.rows.push_back({m._11, m._21, m._31, m._41});
        g_skinning.rows.push_back({m._12, m._22, m._32, m._42});
        g_skinning.rows.push_back({m._13, m._23, m._33, m._43});
    }
    return index;
}

constexpr u64 kNoRoom = kNone; // the low half of a place: the pose of the ticket found no room

bool read_place(u64 value, SkinPlace& place)
{
    if (u32(value) == kNoRoom)
        return false;
    const Chunk& chunk = g_skinning.chunks[u32(value) >> 24];
    place = {chunk.vertices, chunk.history, u32(value) & 0xFFFFFFu};
    return true;
}
} // namespace

u32 skinning_history_stride()
{
    // Two float3; then the short4 position and the short2 texture coordinates of v_model_skinned_0.
    return RImplementation.m_hq_skinning ? 24 : 36;
}

void skinning_create()
{
    const DaDxcDefine quantised{"SKIN_QUANTISED", "1"};
    xr_vector<u8> code;
    const bool compiled = da_dxc_compile_native("da_skinning.hlsl", "main", "cs_6_5", &quantised,
        RImplementation.m_hq_skinning ? 0 : 1, code);
    R_ASSERT2(compiled, "da_skinning.hlsl does not compile");
    R_CHK(HW.pDevice->CreateComputeShader(code.data(), code.size(), nullptr, &g_skinning.shader));
}

void skinning_destroy()
{
    ScopeLock guard(&g_skinning.lock);
    while (g_skinning.chunk_count)
        release(g_skinning.chunks[--g_skinning.chunk_count]);
    g_skinning.pending.store(false, std::memory_order_relaxed);
    g_skinning.claims.clear();
    g_skinning.frame = kNone;
    _RELEASE(g_skinning.shader);
}

bool skinning_place(CKinematics& skeleton, SkinPart& part, SkinPlace& place)
{
    SkinPose& pose = skeleton.skin_pose();
    if (const u64 stamp = pose.stamp.load(std::memory_order_acquire); stamp && u32(stamp >> 32) == Device.dwFrame)
    {
        if (const u64 value = part.place.load(std::memory_order_acquire); u32(value >> 32) == u32(stamp))
            return read_place(value, place);
    }

    ScopeLock guard(&g_skinning.lock);
    begin_frame();
    const u32 ticket = pose_ticket(skeleton);
    u64 value = part.place.load(std::memory_order_relaxed);
    if (u32(value >> 32) != ticket)
    {
        Claim claim{};
        if (take_room(part.vertices, claim.chunk, claim.base))
        {
            if (pose.palette == kNone)
                pose.palette = add_palette(pose.bones);
            if (pose.still)
                pose.palette_previous = pose.palette;
            else if (pose.palette_previous == kNone)
                pose.palette_previous = add_palette(pose.previous);
            claim.source = gvk::BufferAddress(part.source) + u64(part.first) * sizeof(SkinVertex);
            claim.vertices = part.vertices;
            claim.palette = pose.palette;
            claim.palette_previous = pose.palette_previous;
            g_skinning.claims.push_back(claim);
            g_skinning.pending.store(true, std::memory_order_release);
            value = u64(ticket) << 32 | claim.chunk << 24 | claim.base;
        }
        else
        {
            if (!g_skinning.full)
                Msg("! [skinning] no room for a part of %u vertices: %u chunks", part.vertices, g_skinning.chunk_count);
            g_skinning.full = true;
            value = u64(ticket) << 32 | kNoRoom;
        }
        part.place.store(value, std::memory_order_release);
    }
    return read_place(value, place);
}

const xr_vector<Fmatrix>& skinning_previous_bones(CKinematics& skeleton)
{
    SkinPose& pose = skeleton.skin_pose();
    if (const u64 stamp = pose.stamp.load(std::memory_order_acquire); !stamp || u32(stamp >> 32) != Device.dwFrame)
    {
        ScopeLock guard(&g_skinning.lock);
        pose_ticket(skeleton);
    }
    return pose.previous;
}

void skinning_flush()
{
    if (!g_skinning.pending.load(std::memory_order_acquire))
        return;
    ScopeLock guard(&g_skinning.lock);
    // (Claims a frame never drew go with it: their models may be gone.)
    begin_frame();
    g_skinning.pending.store(false, std::memory_order_relaxed);
    xr_vector<Claim>& claims = g_skinning.claims;
    if (claims.empty())
        return;

    // One piece of upload memory: the parts, their palettes, the part of each group.
    ++g_skinning.flush;
    const u64 part_bytes = (claims.size() * sizeof(PartRecord) + 15) & ~u64(15);
    u64 palette_bytes = 0;
    u32 groups = 0;
    for (const Claim& claim : claims)
    {
        for (const u32 index : {claim.palette, claim.palette_previous})
        {
            Palette& palette = g_skinning.palettes[index];
            if (palette.flush == g_skinning.flush)
                continue;
            palette.flush = g_skinning.flush;
            palette.address = palette_bytes;
            palette_bytes += u64(palette.rows) * sizeof(Fvector4);
        }
        groups += (claim.vertices + kGroupVertices - 1) / kGroupVertices;
    }
    gvk::Context* context = HW.get_context(CHW::IMM_CTX_ID);
    const gvk::UploadSpan upload =
        gvk::AllocateUpload(context, part_bytes + palette_bytes + u64(groups) * sizeof(u32), 16);
    if (!upload.cpu)
    {
        claims.clear();
        return;
    }
    u8* bytes = static_cast<u8*>(upload.cpu);
    auto* records = reinterpret_cast<PartRecord*>(bytes);
    auto* group_part = reinterpret_cast<u32*>(bytes + part_bytes + palette_bytes);

    CGpuTimerScope gpu(CGpuTimers::Skinning);
    gvk::SaveComputeSection(context, 0, 2);
    context->CSSetShader(g_skinning.shader, nullptr, 0);
    // A chunk is a dispatch: claims fill the chunks in their order.
    for (u32 first = 0, group = 0; first < claims.size();)
    {
        const u32 chunk = claims[first].chunk;
        const u32 first_group = group;
        u32 i = first;
        for (; i < claims.size() && claims[i].chunk == chunk; ++i)
        {
            const Claim& claim = claims[i];
            const auto palette = [&](u32 index) {
                const Palette& p = g_skinning.palettes[index];
                std::copy_n(&g_skinning.rows[p.first_row], p.rows, reinterpret_cast<Fvector4*>(bytes + part_bytes + p.address));
                return upload.address + part_bytes + p.address;
            };
            records[i] = {claim.source, palette(claim.palette), palette(claim.palette_previous), claim.base, claim.vertices,
                group - first_group, 0};
            const u32 count = (claim.vertices + kGroupVertices - 1) / kGroupVertices;
            std::fill_n(group_part + group, count, i);
            group += count;
        }
        const struct
        {
            u64 parts, group_part;
        } push{upload.address, upload.address + part_bytes + palette_bytes + u64(first_group) * sizeof(u32)};
        gvk::SetComputePushConstants(context, &push, sizeof(push));
        context->CSSetUnorderedAccessViews(0, 2, g_skinning.chunks[chunk].writes, nullptr);
        context->Dispatch(group - first_group, 1, 1);
        first = i;
    }
    gvk::RestoreComputeSection(context);
    claims.clear();
}
} // namespace xray::render
