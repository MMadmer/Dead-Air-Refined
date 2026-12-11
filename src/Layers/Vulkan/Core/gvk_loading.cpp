// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The loading screen's presenter through Vulkan (xrEngine/da_loading_presenter.h). It behaves as the Direct3D 11 one
// of the DirectX renderers (xrRenderDX11/da_loading_d3d11.cpp) and shares nothing with the renderer: a thread, a popup
// window over the game's client area, a Vulkan instance, device, queue, command pool and swap chain of its own on the
// adapter the renderer chose. Layers are made on the processor and drawn as textured quads; a video is taken from the
// Media Foundation media engine in system memory (a WIC bitmap) and plays its sound through the engine; a mod's shader
// is compiled to SPIR-V by the shader library (gvk_shader.h). Any failure leaves the backend unusable or the layer
// skipped, and the game draws the loading screen itself between its steps.

// The engine's platform header sets NOMINMAX itself.
#undef NOMINMAX
#include "Common/Common.hpp"
#include "xrCore/xrCore.h"
#include "xrEngine/Engine.h"
#include "xrEngine/da_loading_presenter.h"
#include "xrEngine/da_watchdog.h"
#include "xrEngine/da_media.h"
#include "xrEngine/xrTheora_Surface.h"

#include "gvk_loading.h"
#include "vk_loader.h"
#include "vk_api.h"
#include "gvk_shader.h"

#include <oleauto.h>
// The Media Foundation GUIDs this file names are defined here: nothing links a Media Foundation library, its functions
// are taken from mfplat.dll where the system has it (a Windows N without its Media Feature Pack has not).
#include <initguid.h>
// The media engine's declarations are Windows 8's; the engine's headers are set for 7 (the game runs on 10 and later).
#pragma push_macro("WINVER")
#undef WINVER
#define WINVER 0x0A00
#include <mfmediaengine.h>
#pragma pop_macro("WINVER")
#include <wincodec.h>

#include <atomic>
#include <cmath>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <regex>
#include <thread>
#include <unordered_map>

namespace gvk::loading
{
namespace
{
namespace gs = gvk::shader;
using impl::Api;
using impl::ResultText;

template <class T>
void release(T*& p)
{
    if (p)
        p->Release();
    p = nullptr;
}

std::wstring widen(pcstr s)
{
    const int n = MultiByteToWideChar(CP_ACP, 0, s, -1, nullptr, 0);
    std::wstring w(n > 0 ? size_t(n - 1) : 0, L'\0');
    if (n > 1)
        MultiByteToWideChar(CP_ACP, 0, s, -1, w.data(), n);
    return w;
}

constexpr u32 kFrames = 2;
// The swap chain's format code the media engine is asked for (B8G8R8A8_UNORM in the graphics infrastructure's list).
constexpr UINT32 kVideoOutputBgra = 87;
// WIC's factory and its 32-bit BGRA format: their definitions live in a library nothing here links.
constexpr GUID kWicFactory = { 0xcacaf262, 0x9370, 0x4615, { 0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a } };
constexpr GUID kWicBgra = { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0f } };

// ---- the device's own shaders --------------------------------------------------------------------------------

// A quad of a rectangle in screen pixels, its texture rectangle and colour: the layout of the game's
// stub_notransform_t output (v2p_TL), so a mod's pixel shader written for the game takes it as it is. Vulkan's
// clip space has y down.
constexpr char quad_vs[] = R"(
struct Quad { float4 rect; float4 uv; float4 color; float4 screen; };
[[vk::push_constant]] Quad quad;
struct v2p { float2 Tex0 : TEXCOORD0; float4 Color : COLOR; float4 HPos : SV_Position; };
v2p main(uint id : SV_VertexID)
{
    float2 k = float2(id & 1, id >> 1);
    float2 p = lerp(quad.rect.xy, quad.rect.zw, k);
    v2p o;
    o.HPos = float4(p.x * quad.screen.z * 2.0 - 1.0, p.y * quad.screen.w * 2.0 - 1.0, 0.0, 1.0);
    o.Tex0 = lerp(quad.uv.xy, quad.uv.zw, k);
    o.Color = quad.color;
    return o;
})";

// a picture or a frame, straight alpha, tinted
constexpr char picture_ps[] = R"(
Texture2D s_base : register(t0);
SamplerState smp : register(s0);
struct v2p { float2 Tex0 : TEXCOORD0; float4 Color : COLOR; float4 HPos : SV_Position; };
float4 main(v2p I) : SV_Target { return s_base.Sample(smp, I.Tex0) * I.Color; })";

constexpr const wchar_t* kCompileArgs[] = { L"-Wno-conversion", L"-Wno-for-redefinition", L"-Wno-effects-syntax", L"-I", L"." };

struct QuadConstants
{
    Fvector4 rect, uv, color, screen;
};

Fvector4 rgba(u32 argb)
{
    return { color_get_R(argb) / 255.f, color_get_G(argb) / 255.f, color_get_B(argb) / 255.f, color_get_A(argb) / 255.f };
}

// The include files of the game's shaders, read through the file system like the game reads them.
bool include_shader(void*, const char* file, std::string& text)
{
    xr_vector<xr_string> parts;
    xr_string part;
    for (const char* p = file;; ++p)
    {
        if (*p == '/' || *p == '\\' || !*p)
        {
            if (part == "..")
            {
                if (!parts.empty())
                    parts.pop_back();
            }
            else if (!part.empty() && part != ".")
                parts.push_back(part);
            part.clear();
            if (!*p)
                break;
        }
        else
            part += *p;
    }
    if (parts.empty())
        return false;
    xr_string path = "r3";
    for (const xr_string& p : parts)
        path += "\\" + p;
    IReader* reader = FS.r_open("$game_shaders$", path.c_str());
    if (!reader)
        return false;
    text.assign(static_cast<const char*>(reader->pointer()), reader->length());
    FS.r_close(reader);
    return true;
}

bool compile(pcstr source, size_t size, pcstr name, pcstr target, bool includes, std::vector<uint32_t>& spirv,
    gs::Reflection& reflection)
{
    gs::CompileRequest request;
    request.source = source;
    request.size = size;
    request.name = name;
    request.entry = "main";
    request.target = target;
    request.hlsl = 2018;
    request.args = kCompileArgs;
    request.argCount = u32(std::size(kCompileArgs));
    request.include = includes ? &include_shader : nullptr;
    gs::CompileResult result;
    if (!gs::Compile(request, result))
    {
        Msg("! [loading] %s: %s", name, result.messages.empty() ? "not compiled" : result.messages.c_str());
        return false;
    }
    std::string error;
    if (!gs::Reflect(result.spirv.data(), result.spirv.size(), reflection, error))
    {
        Msg("! [loading] %s: %s", name, error.c_str());
        return false;
    }
    spirv = std::move(result.spirv);
    return true;
}

VkBlendFactor blend_factor(const xr_string& s, VkBlendFactor fallback)
{
    static const std::pair<pcstr, VkBlendFactor> table[] = { { "zero", VK_BLEND_FACTOR_ZERO }, { "one", VK_BLEND_FACTOR_ONE },
        { "srccolor", VK_BLEND_FACTOR_SRC_COLOR }, { "invsrccolor", VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR },
        { "srcalpha", VK_BLEND_FACTOR_SRC_ALPHA }, { "invsrcalpha", VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA },
        { "destalpha", VK_BLEND_FACTOR_DST_ALPHA }, { "invdestalpha", VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA },
        { "destcolor", VK_BLEND_FACTOR_DST_COLOR }, { "invdestcolor", VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR } };
    for (const auto& [name, factor] : table)
        if (s == name)
            return factor;
    return fallback;
}

// ---- the device ----------------------------------------------------------------------------------------------

struct Buffer
{
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    u8* mapped{};
    VkDeviceSize size{};
};

struct Texture
{
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
    u32 width{}, height{}, mips{ 1 };
    // the first upload is recorded: the image may be sampled
    bool written{};
    explicit operator bool() const { return written; }
};

// Host memory the processor writes and the queue reads within one submission: frames' uploads and constants.
struct Arena
{
    Buffer buffer;
    VkDeviceSize used{};
};

struct Span
{
    VkBuffer buffer{};
    VkDeviceSize offset{};
    u8* data{};
};

class Gpu
{
public:
    Api vk{};
    VkInstance instance{};
    VkPhysicalDevice physical{};
    VkDevice device{};
    VkQueue queue{};
    // the renderer's graphics queue's lock when the presenter has no queue of its own, and the lock the game's thread
    // holds around a swap chain's change (vk_layer.h, Device::quietLock)
    std::mutex* queueLock{};
    std::recursive_mutex* quietLock{};
    std::atomic<int>* quietChanging{};
    // every present and swap chain change of the process, one at a time (vk_api.h, SwapChainGateFunction)
    std::recursive_mutex* swapChainGate{};
    // set when the game left this thread behind: the device may be gone, nothing of it is touched again
    const std::atomic<bool>* abandoned{};
    u32 family{};
    VkPhysicalDeviceMemoryProperties memory{};
    VkDeviceSize uniformAlign{ 256 };
    bool bc{};
    bool lost{};
    // the calls the core's table does not carry
    PFN_vkResetCommandBuffer resetCommandBuffer{};
    PFN_vkCmdSetViewport cmdSetViewport{};
    PFN_vkCmdSetScissor cmdSetScissor{};

    // what the frames submitted so far and the ones the queue finished
    u64 submitted{}, completed{};

    // the batch of uploads made outside the frames, waited for at once
    VkCommandPool pool{};
    VkCommandBuffer setupCmd{};
    VkFence setupFence{};
    Arena setupArena;
    bool setupOpen{};

    // the frame being recorded and its arena
    VkCommandBuffer frameCmd{};
    Arena* frameArena{};

    void check(VkResult result, pcstr what)
    {
        if (result == VK_ERROR_DEVICE_LOST && !lost)
        {
            lost = true;
            Msg("! [loading] the device was lost (%s): the game draws its loading screens between its steps", what);
        }
    }

    // The queue to itself for a submit, a present or a wait. It answers its window while it waits and never waits for
    // the queue's lock holding the device's: the game's thread may hold either while its own window waits for this one.
    struct Held
    {
        std::unique_lock<std::recursive_mutex> quiet;
        std::unique_lock<std::mutex> queue;
    };
    Held hold()
    {
        Held held;
        while (true)
        {
            park_if_abandoned();
            if (quietLock)
            {
                held.quiet = LockPumping(*quietLock);
                if (quietChanging && quietChanging->load() > 0)
                {
                    held.quiet = {};
                    WaitForSentMessages();
                    continue;
                }
            }
            if (!queueLock)
                return held;
            held.queue = std::unique_lock(*queueLock, std::try_to_lock);
            if (held.queue.owns_lock())
                return held;
            held.quiet = {};
            WaitForSentMessages();
        }
    }

    // Taken last, inside hold() where the queue is used too; past its limit the call goes on beside the holder.
    std::unique_lock<std::recursive_mutex> gate() const
    {
        return swapChainGate ? LockPumping(*swapChainGate, kSwapChainGateLimitMs) : std::unique_lock<std::recursive_mutex>{};
    }

    void park_if_abandoned() const
    {
        if (abandoned && abandoned->load())
            for (;;)
                Sleep(INFINITE);
    }

    // ---- objects retired while the queue may still read them ----

    void retire(std::function<void()> destroy) { m_garbage.push_back({ submitted + 1, std::move(destroy) }); }

    void collect(bool all)
    {
        auto it = std::remove_if(m_garbage.begin(), m_garbage.end(), [&](auto& g) {
            if (!all && g.first > completed)
                return false;
            g.second();
            return true;
        });
        m_garbage.erase(it, m_garbage.end());
    }

    // The presenter's queue only: the device is the renderer's, whose queues others submit to meanwhile. The queue is
    // held for an empty submit and its fence waited for with no lock held; a wait that does not end in 5 s counts as
    // a lost device, and what the queue may still read is then left as it is.
    void idle()
    {
        if (queue)
        {
            VkFenceCreateInfo fi{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
            VkFence fence{};
            if (vk.vkCreateFence(device, &fi, nullptr, &fence) != VK_SUCCESS)
            {
                const auto held = hold();
                check(vk.vkQueueWaitIdle(queue), "vkQueueWaitIdle");
            }
            else
            {
                VkResult result;
                {
                    const auto held = hold();
                    result = vk.vkQueueSubmit(queue, 0, nullptr, fence);
                }
                if (result == VK_SUCCESS)
                    result = vk.vkWaitForFences(device, 1, &fence, VK_TRUE, 5'000'000'000ull);
                if (result == VK_TIMEOUT)
                {
                    check(VK_ERROR_DEVICE_LOST, "the queue's idle wait");
                    return;
                }
                check(result, "the queue's idle wait");
                vk.vkDestroyFence(device, fence, nullptr);
            }
        }
        completed = submitted;
        collect(true);
    }

    // ---- memory ----

    u32 memory_type(u32 bits, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred = 0) const
    {
        for (const VkMemoryPropertyFlags want : { required | preferred, required })
            for (u32 i = 0; i < memory.memoryTypeCount; ++i)
                if ((bits & (1u << i)) && (memory.memoryTypes[i].propertyFlags & want) == want)
                    return i;
        return ~0u;
    }

    bool make_buffer(VkDeviceSize size, VkBufferUsageFlags usage, Buffer& out, bool readback = false)
    {
        out = {};
        VkBufferCreateInfo bi{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        bi.size = size;
        bi.usage = usage;
        if (vk.vkCreateBuffer(device, &bi, nullptr, &out.buffer) != VK_SUCCESS)
            return false;
        VkMemoryRequirements req;
        vk.vkGetBufferMemoryRequirements(device, out.buffer, &req);
        const u32 type = memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            readback ? VK_MEMORY_PROPERTY_HOST_CACHED_BIT : 0);
        VkMemoryAllocateInfo ai{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
        ai.allocationSize = req.size;
        ai.memoryTypeIndex = type;
        void* mapped = nullptr;
        if (type == ~0u || vk.vkAllocateMemory(device, &ai, nullptr, &out.memory) != VK_SUCCESS ||
            vk.vkBindBufferMemory(device, out.buffer, out.memory, 0) != VK_SUCCESS ||
            vk.vkMapMemory(device, out.memory, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS)
        {
            destroy(out);
            return false;
        }
        out.mapped = static_cast<u8*>(mapped);
        out.size = size;
        return true;
    }

    void destroy(Buffer& b)
    {
        if (b.buffer)
            vk.vkDestroyBuffer(device, b.buffer, nullptr);
        if (b.memory)
            vk.vkFreeMemory(device, b.memory, nullptr);
        b = {};
    }

    void retire(Buffer& b)
    {
        if (b.buffer || b.memory)
            retire([this, b]() mutable { destroy(b); });
        b = {};
    }

    // A piece of an arena; a full one is replaced by a larger one, the old kept until the queue is done with it.
    bool alloc(Arena& arena, VkDeviceSize size, VkDeviceSize align, Span& out)
    {
        VkDeviceSize offset = (arena.used + align - 1) / align * align;
        if (!arena.buffer.buffer || offset + size > arena.buffer.size)
        {
            const VkDeviceSize grown = std::max<VkDeviceSize>({ VkDeviceSize(1) << 20, arena.buffer.size * 2, size + align });
            retire(arena.buffer);
            if (!make_buffer(grown, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, arena.buffer))
                return false;
            offset = 0;
        }
        out = { arena.buffer.buffer, offset, arena.buffer.mapped + offset };
        arena.used = offset + size;
        return true;
    }

    // ---- textures ----

    bool make_texture(u32 w, u32 h, VkFormat format, u32 mips, Texture& out, bool opaque = false)
    {
        retire(out);
        VkImageCreateInfo ii{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
        ii.imageType = VK_IMAGE_TYPE_2D;
        ii.format = format;
        ii.extent = { w, h, 1 };
        ii.mipLevels = mips;
        ii.arrayLayers = 1;
        ii.samples = VK_SAMPLE_COUNT_1_BIT;
        ii.tiling = VK_IMAGE_TILING_OPTIMAL;
        ii.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vk.vkCreateImage(device, &ii, nullptr, &out.image) != VK_SUCCESS)
            return false;
        VkMemoryRequirements req;
        vk.vkGetImageMemoryRequirements(device, out.image, &req);
        VkMemoryAllocateInfo ai{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
        ai.allocationSize = req.size;
        ai.memoryTypeIndex = memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (ai.memoryTypeIndex == ~0u)
            ai.memoryTypeIndex = memory_type(req.memoryTypeBits, 0);
        VkImageViewCreateInfo vi{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        vi.image = out.image;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = format;
        // a video's frame and a picture without alpha read as opaque
        if (opaque)
            vi.components.a = VK_COMPONENT_SWIZZLE_ONE;
        vi.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, mips, 0, 1 };
        if (ai.memoryTypeIndex == ~0u || vk.vkAllocateMemory(device, &ai, nullptr, &out.memory) != VK_SUCCESS ||
            vk.vkBindImageMemory(device, out.image, out.memory, 0) != VK_SUCCESS ||
            vk.vkCreateImageView(device, &vi, nullptr, &out.view) != VK_SUCCESS)
        {
            destroy(out);
            return false;
        }
        out.width = w;
        out.height = h;
        out.mips = mips;
        return true;
    }

    void destroy(Texture& t)
    {
        if (t.view)
            vk.vkDestroyImageView(device, t.view, nullptr);
        if (t.image)
            vk.vkDestroyImage(device, t.image, nullptr);
        if (t.memory)
            vk.vkFreeMemory(device, t.memory, nullptr);
        t = {};
    }

    void retire(Texture& t)
    {
        if (t.image || t.memory)
            retire([this, t]() mutable { destroy(t); });
        t = {};
    }

    // Records the copy of `regions` of `buffer` into the whole texture, between the barriers that order it after
    // every earlier read of the texture and before every later one.
    void record_upload(VkCommandBuffer cmd, Texture& t, VkBuffer buffer, const VkBufferImageCopy* regions, u32 count)
    {
        VkImageMemoryBarrier2 b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
        b.srcStageMask = t.written ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_2_NONE;
        b.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        b.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = t.image;
        b.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, t.mips, 0, 1 };
        VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
        dep.imageMemoryBarrierCount = 1;
        dep.pImageMemoryBarriers = &b;
        vk.vkCmdPipelineBarrier2(cmd, &dep);
        vk.vkCmdCopyBufferToImage(cmd, buffer, t.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, count, regions);
        b.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        b.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vk.vkCmdPipelineBarrier2(cmd, &dep);
        t.written = true;
    }

    VkCommandBuffer setup()
    {
        if (!setupOpen)
        {
            check(resetCommandBuffer(setupCmd, 0), "vkResetCommandBuffer");
            VkCommandBufferBeginInfo bi{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
            bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            vk.vkBeginCommandBuffer(setupCmd, &bi);
            setupArena.used = 0;
            setupOpen = true;
        }
        return setupCmd;
    }

    // The uploads made outside a frame: submitted and waited for.
    void finish_setup()
    {
        if (!setupOpen)
            return;
        setupOpen = false;
        vk.vkEndCommandBuffer(setupCmd);
        VkCommandBufferSubmitInfo cb{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
        cb.commandBuffer = setupCmd;
        VkSubmitInfo2 si{ VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
        si.commandBufferInfoCount = 1;
        si.pCommandBufferInfos = &cb;
        vk.vkResetFences(device, 1, &setupFence);
        VkResult result;
        {
            const auto held = hold();
            result = vk.vkQueueSubmit2(queue, 1, &si, setupFence);
        }
        if (result == VK_SUCCESS)
            result = vk.vkWaitForFences(device, 1, &setupFence, VK_TRUE, 5'000'000'000ull);
        check(result == VK_TIMEOUT ? VK_ERROR_DEVICE_LOST : result, "an upload");
    }

    // A whole texture of tight rows from the processor, outside a frame.
    bool upload_now(Texture& t, const void* pixels, u32 rowBytes, u32 rows)
    {
        Span s;
        const VkCommandBuffer cmd = setup();
        if (!alloc(setupArena, VkDeviceSize(rowBytes) * rows, 16, s))
            return false;
        CopyMemory(s.data, pixels, size_t(rowBytes) * rows);
        VkBufferImageCopy region{};
        region.bufferOffset = s.offset;
        region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        region.imageExtent = { t.width, t.height, 1 };
        record_upload(cmd, t, s.buffer, &region, 1);
        return true;
    }

    // A frame of what moves: the copy is recorded into the frame being recorded; the caller writes `h` rows of
    // `rowPixels` 32-bit texels at the pointer before the frame is submitted.
    u8* stream(Texture& t, u32 w, u32 h, u32 rowPixels)
    {
        Span s;
        if (!frameCmd || !alloc(*frameArena, VkDeviceSize(rowPixels) * h * 4, 16, s))
            return nullptr;
        VkBufferImageCopy region{};
        region.bufferOffset = s.offset;
        region.bufferRowLength = rowPixels;
        region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        region.imageExtent = { std::min(w, t.width), std::min(h, t.height), 1 };
        record_upload(frameCmd, t, s.buffer, &region, 1);
        return s.data;
    }

    bool sampled(VkFormat format)
    {
        VkFormatProperties fp{};
        vk.vkGetPhysicalDeviceFormatProperties(physical, format, &fp);
        return (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0;
    }

    // A .dds of the file system - the formats the game's interface uses - with its mips.
    bool load_dds(pcstr name, Texture& out)
    {
        string_path fn;
        if (!FS.exist(fn, "$game_textures$", name, ".dds"))
            return false;
        IReader* file = FS.r_open(fn);
        if (!file)
            return false;
        const u8* data = static_cast<const u8*>(file->pointer());
        const size_t size = file->length();
        bool ok = false;
        if (size >= 128 && *reinterpret_cast<const u32*>(data) == 0x20534444u)
        {
            const u32* h = reinterpret_cast<const u32*>(data + 4);
            const u32 height = h[2], width = h[3], mips = std::max(h[6], 1u);
            const u32 pfFlags = h[19], fourcc = h[20], bits = h[21], rmask = h[22];
            size_t offset = 128;
            VkFormat format = VK_FORMAT_UNDEFINED;
            u32 block = 0; // bytes per 4x4 block, 0 for a plain format
            u32 bpp = 0;
            bool opaque = false;
            const auto cc = [](char a, char b, char c, char d) { return u32(u8(a)) | u32(u8(b)) << 8 | u32(u8(c)) << 16 | u32(u8(d)) << 24; };
            if (pfFlags & 4)
            {
                if (fourcc == cc('D', 'X', 'T', '1'))
                    format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK, block = 8;
                else if (fourcc == cc('D', 'X', 'T', '3'))
                    format = VK_FORMAT_BC2_UNORM_BLOCK, block = 16;
                else if (fourcc == cc('D', 'X', 'T', '5'))
                    format = VK_FORMAT_BC3_UNORM_BLOCK, block = 16;
                else if (fourcc == cc('A', 'T', 'I', '1') || fourcc == cc('B', 'C', '4', 'U'))
                    format = VK_FORMAT_BC4_UNORM_BLOCK, block = 8;
                else if (fourcc == cc('A', 'T', 'I', '2') || fourcc == cc('B', 'C', '5', 'U'))
                    format = VK_FORMAT_BC5_UNORM_BLOCK, block = 16;
                else if (fourcc == cc('D', 'X', '1', '0') && size >= 148)
                {
                    // the extended header's format, by its number in the graphics infrastructure's list
                    offset = 148;
                    switch (*reinterpret_cast<const u32*>(data + 128))
                    {
                    case 71: format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK, block = 8; break;
                    case 72: format = VK_FORMAT_BC1_RGBA_SRGB_BLOCK, block = 8; break;
                    case 74: format = VK_FORMAT_BC2_UNORM_BLOCK, block = 16; break;
                    case 75: format = VK_FORMAT_BC2_SRGB_BLOCK, block = 16; break;
                    case 77: format = VK_FORMAT_BC3_UNORM_BLOCK, block = 16; break;
                    case 78: format = VK_FORMAT_BC3_SRGB_BLOCK, block = 16; break;
                    case 80: format = VK_FORMAT_BC4_UNORM_BLOCK, block = 8; break;
                    case 83: format = VK_FORMAT_BC5_UNORM_BLOCK, block = 16; break;
                    case 95: format = VK_FORMAT_BC6H_UFLOAT_BLOCK, block = 16; break;
                    case 98: format = VK_FORMAT_BC7_UNORM_BLOCK, block = 16; break;
                    case 99: format = VK_FORMAT_BC7_SRGB_BLOCK, block = 16; break;
                    case 28: format = VK_FORMAT_R8G8B8A8_UNORM, bpp = 32; break;
                    case 29: format = VK_FORMAT_R8G8B8A8_SRGB, bpp = 32; break;
                    case 87: format = VK_FORMAT_B8G8R8A8_UNORM, bpp = 32; break;
                    case 91: format = VK_FORMAT_B8G8R8A8_SRGB, bpp = 32; break;
                    case 88: format = VK_FORMAT_B8G8R8A8_UNORM, bpp = 32, opaque = true; break;
                    default: break;
                    }
                }
            }
            else if ((pfFlags & 0x40) && bits == 32)
            {
                format = rmask == 0x000000FFu ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_B8G8R8A8_UNORM;
                bpp = 32;
            }
            if (block && !bc)
                format = VK_FORMAT_UNDEFINED;
            if (format != VK_FORMAT_UNDEFINED && sampled(format))
            {
                VkBufferImageCopy regions[16];
                u32 levels = 0;
                const size_t first = offset;
                u32 w = width, hh = height;
                for (u32 m = 0; m < mips && m < std::size(regions); ++m)
                {
                    const u32 pitch = block ? std::max(1u, (w + 3) / 4) * block : w * bpp / 8;
                    const u32 rows = block ? std::max(1u, (hh + 3) / 4) : hh;
                    if (offset + size_t(pitch) * rows > size)
                        break;
                    VkBufferImageCopy& r = regions[levels++];
                    r = {};
                    r.bufferOffset = offset - first;
                    r.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, m, 0, 1 };
                    r.imageExtent = { w, hh, 1 };
                    offset += size_t(pitch) * rows;
                    w = std::max(1u, w / 2);
                    hh = std::max(1u, hh / 2);
                }
                Span s;
                const VkCommandBuffer cmd = levels ? setup() : VK_NULL_HANDLE;
                if (levels && make_texture(width, height, format, levels, out, opaque) &&
                    alloc(setupArena, offset - first, 16, s))
                {
                    CopyMemory(s.data, data + first, offset - first);
                    for (u32 i = 0; i < levels; ++i)
                        regions[i].bufferOffset += s.offset;
                    record_upload(cmd, out, s.buffer, regions, levels);
                    ok = true;
                }
            }
        }
        FS.r_close(file);
        if (!ok)
            retire(out);
        return ok;
    }

private:
    xr_vector<std::pair<u64, std::function<void()>>> m_garbage;
};

// ---- what moves: a video with its sound, a GIF, a Theora video ---------------------------------------------

// Media Foundation's functions the presenter calls.
struct MediaFoundation
{
    using Startup = HRESULT(STDAPICALLTYPE*)(ULONG, DWORD);
    using Shutdown = HRESULT(STDAPICALLTYPE*)();
    using CreateAttributes = HRESULT(STDAPICALLTYPE*)(IMFAttributes**, UINT32);
    using CreateStream = HRESULT(STDAPICALLTYPE*)(IStream*, IMFByteStream**);
    // MF_VERSION of the Windows 7 SDK and later, MFSTARTUP_LITE
    static constexpr ULONG kVersion = 0x00020070;
    static constexpr DWORD kLite = 1;

    Startup startup{};
    Shutdown shutdown{};
    CreateAttributes createAttributes{};
    CreateStream createStream{};

    bool load()
    {
        const HMODULE module = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module)
            return false;
        startup = reinterpret_cast<Startup>(GetProcAddress(module, "MFStartup"));
        shutdown = reinterpret_cast<Shutdown>(GetProcAddress(module, "MFShutdown"));
        createAttributes = reinterpret_cast<CreateAttributes>(GetProcAddress(module, "MFCreateAttributes"));
        createStream = reinterpret_cast<CreateStream>(GetProcAddress(module, "MFCreateMFByteStreamOnStream"));
        return startup && shutdown && createAttributes && createStream;
    }
} mf;

struct Source
{
    virtual ~Source() = default;
    // Brings the frame to the time (da_media_time), recording an upload into the frame when it changed; the texture,
    // or null while there is none yet.
    virtual const Texture* frame(u32 time) = 0;
    virtual void volume(float) {}
};

// A video through the Media Foundation media engine: decoded in system memory, its sound played by the engine itself,
// looped. Its frames are taken into a WIC bitmap on a thread of the video's own: the first transfer starts the
// engine's colour converter and costs over half a second, and a decoder may stall on a frame at any time - the
// presenter's thread only uploads the newest frame taken.
class VideoSource final : public Source, public IMFMediaEngineNotify
{
    std::atomic<ULONG> m_refs{ 1 };
    IMFMediaEngine* m_engine{};
    IWICImagingFactory* m_wic;
    IWICBitmap* m_bitmap{};
    Texture m_frame;
    Gpu& m_gpu;
    xr_string m_name;
    std::thread m_taker;
    std::atomic<bool> m_quit{};
    // The engine serialises its calls, a volume set during a transfer waits for it: the taker sets it.
    std::atomic<float> m_volume{};
    float m_set{ -1.f };
    // the newest frame taken, tight BGRA rows, and whether the presenter has it yet
    std::mutex m_lock;
    xr_vector<u8> m_pixels;
    u32 m_w{}, m_h{};
    bool m_fresh{};

    void take()
    {
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        while (!m_quit.load(std::memory_order_relaxed))
        {
            if (const float v = m_volume.load(std::memory_order_relaxed); v != m_set)
                m_engine->SetVolume(m_set = v);
            LONGLONG pts;
            DWORD w = 0, h = 0;
            if (m_engine->OnVideoStreamTick(&pts) != S_OK || FAILED(m_engine->GetNativeVideoSize(&w, &h)) || !w || !h)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(4));
                continue;
            }
            UINT bw = 0, bh = 0;
            if (m_bitmap && (FAILED(m_bitmap->GetSize(&bw, &bh)) || bw != w || bh != h))
                release(m_bitmap);
            if (!m_bitmap && FAILED(m_wic->CreateBitmap(w, h, kWicBgra, WICBitmapCacheOnLoad, &m_bitmap)))
            {
                release(m_bitmap);
                break;
            }
            const MFVideoNormalizedRect src{ 0.f, 0.f, 1.f, 1.f };
            const RECT dst{ 0, 0, LONG(w), LONG(h) };
            const MFARGB border{ 0, 0, 0, 255 };
            if (FAILED(m_engine->TransferVideoFrame(m_bitmap, &src, &dst, &border)))
                continue;
            const WICRect all{ 0, 0, INT(w), INT(h) };
            IWICBitmapLock* lock = nullptr;
            UINT stride = 0, bytes = 0;
            BYTE* pixels = nullptr;
            if (SUCCEEDED(m_bitmap->Lock(&all, WICBitmapLockRead, &lock)) && SUCCEEDED(lock->GetStride(&stride)) &&
                SUCCEEDED(lock->GetDataPointer(&bytes, &pixels)) && pixels && stride >= w * 4 && bytes >= stride * (h - 1) + w * 4)
            {
                std::lock_guard guard(m_lock);
                m_pixels.resize(size_t(w) * h * 4);
                for (u32 y = 0; y < h; ++y)
                    CopyMemory(m_pixels.data() + size_t(y) * w * 4, pixels + size_t(y) * stride, size_t(w) * 4);
                m_w = w;
                m_h = h;
                m_fresh = true;
            }
            release(lock);
        }
        release(m_bitmap);
        if (com)
            CoUninitialize();
    }

public:
    VideoSource(Gpu& gpu, IWICImagingFactory* wic) : m_wic(wic), m_gpu(gpu) {}
    ~VideoSource() override
    {
        m_quit.store(true);
        if (m_taker.joinable())
            m_taker.join();
        if (m_engine)
            m_engine->Shutdown();
        release(m_engine);
        m_gpu.retire(m_frame);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override
    {
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMFMediaEngineNotify))
        {
            *out = static_cast<IMFMediaEngineNotify*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }
    // (Owned by the presenter; the engine's references come and go with it.)
    ULONG STDMETHODCALLTYPE Release() override { return --m_refs; }
    HRESULT STDMETHODCALLTYPE EventNotify(DWORD event, DWORD_PTR, DWORD) override
    {
        if (event == MF_MEDIA_ENGINE_EVENT_ERROR)
            Msg("! [loading] %s: the video cannot be played", m_name.c_str());
        return S_OK;
    }

    bool open(pcstr fn, float vol)
    {
        m_name = fn;
        IMFMediaEngineClassFactory* factory = nullptr;
        IMFAttributes* attributes = nullptr;
        // No device manager: the engine serves frames decoded in system memory.
        bool ok = SUCCEEDED(CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
            SUCCEEDED(mf.createAttributes(&attributes, 2)) &&
            SUCCEEDED(attributes->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, static_cast<IMFMediaEngineNotify*>(this))) &&
            SUCCEEDED(attributes->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, kVideoOutputBgra)) &&
            SUCCEEDED(factory->CreateInstance(0, attributes, &m_engine));
        release(attributes);
        release(factory);
        if (!ok)
            return false;

        // A loose file plays from its path; one of an archive through a stream over the archive's bytes.
        const std::wstring name = widen(fn);
        BSTR url = SysAllocString(name.c_str());
        const CLocatorAPI::file* desc = FS.GetFileDesc(fn);
        if (desc && desc->vfs == std::numeric_limits<size_t>::max())
            ok = SUCCEEDED(m_engine->SetSource(url));
        else
        {
            IMFMediaEngineEx* ex = nullptr;
            IMFByteStream* bytes = nullptr;
            IStream* stream = da_media_open_stream(fn);
            ok = stream && SUCCEEDED(m_engine->QueryInterface(IID_PPV_ARGS(&ex))) &&
                SUCCEEDED(mf.createStream(stream, &bytes)) && SUCCEEDED(ex->SetSourceFromByteStream(bytes, url));
            release(bytes);
            release(ex);
            if (stream)
                stream->Release();
        }
        SysFreeString(url);
        if (!ok)
            return false;
        m_engine->SetLoop(TRUE);
        m_engine->SetVolume(m_set = vol);
        m_volume.store(vol);
        if (FAILED(m_engine->Play()))
            return false;
        m_taker = std::thread([this] { take(); });
        return true;
    }

    const Texture* frame(u32) override
    {
        std::lock_guard guard(m_lock);
        if (m_fresh)
        {
            m_fresh = false;
            if ((m_frame.width != m_w || m_frame.height != m_h || !m_frame.image) &&
                !m_gpu.make_texture(m_w, m_h, VK_FORMAT_B8G8R8A8_UNORM, 1, m_frame, true))
                return nullptr;
            if (u8* to = m_gpu.stream(m_frame, m_w, m_h, m_w))
                CopyMemory(to, m_pixels.data(), m_pixels.size());
        }
        return m_frame ? &m_frame : nullptr;
    }

    void volume(float v) override { m_volume.store(v, std::memory_order_relaxed); }
};

// a GIF of da_media.cpp, its frames uploaded as they change
class GifSource final : public Source
{
    CDaMediaSource* m_gif;
    Texture m_frame;
    Gpu& m_gpu;

public:
    GifSource(Gpu& gpu, CDaMediaSource* gif) : m_gif(gif), m_gpu(gpu)
    {
        if (gpu.make_texture(gif->Width(), gif->Height(), VK_FORMAT_R8G8B8A8_UNORM, 1, m_frame))
            gpu.upload_now(m_frame, gif->Pixels(), gif->Width() * 4, gif->Height());
    }
    ~GifSource() override
    {
        m_gpu.retire(m_frame);
        xr_delete(m_gif);
    }
    const Texture* frame(u32 time) override
    {
        if (m_frame.view && m_gif->Update(time))
            if (u8* to = m_gpu.stream(m_frame, m_gif->Width(), m_gif->Height(), m_gif->Width()))
                CopyMemory(to, m_gif->Pixels(), size_t(m_gif->Width()) * m_gif->Height() * 4);
        return m_frame ? &m_frame : nullptr;
    }
};

// A Theora video as the game plays it, its frame in the corner of a power-of-two texture like the game's, in
// colour (the game turns its YUV into colour in a shader of its own).
class TheoraSource final : public Source
{
    CTheoraSurface* m_theora;
    Texture m_frame;
    Gpu& m_gpu;

public:
    TheoraSource(Gpu& gpu, CTheoraSurface* theora) : m_theora(theora), m_gpu(gpu)
    {
        gpu.make_texture(theora->Width(false), theora->Height(false), VK_FORMAT_B8G8R8A8_UNORM, 1, m_frame);
    }
    ~TheoraSource() override
    {
        m_gpu.retire(m_frame);
        xr_delete(m_theora);
    }
    const Texture* frame(u32 time) override
    {
        if (m_frame.view && m_theora->Update(time))
        {
            const u32 w = m_theora->Width(true), h = m_theora->Height(true);
            if (u8* to = m_gpu.stream(m_frame, w, h, m_frame.width))
            {
                int pos = 0;
                m_theora->DecompressFrame(reinterpret_cast<u32*>(to), m_frame.width - w, pos);
            }
        }
        return m_frame ? &m_frame : nullptr;
    }
};

// ---- a program: the quad's vertex shader with a pixel shader, its bindings and blend -------------------------

struct Program
{
    enum class Role : u8
    {
        Base, // the static's own texture: a picture, a frame
        Extra, // a texture the .s names
        Blank, // a texture nothing gives: reads as zero, as an unbound one does in Direct3D
        Sampler,
        Globals, // $Globals, filled by name
        Zero, // another constant buffer: zeros
    };
    struct Slot
    {
        u32 binding;
        VkDescriptorType type;
        Role role;
        u32 index; // Extra: the texture; Sampler: 0 clamp, 1 wrap, 2 point
        u32 size; // a constant buffer's bytes
    };
    struct Var
    {
        xr_string name;
        u32 offset, size;
    };

    VkShaderModule ps{};
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkPipeline pipeline{};
    xr_vector<Slot> slots;
    xr_vector<u8> globalsData;
    xr_vector<Var> vars;
    xr_vector<Texture> extras;

    void set(pcstr name, const Fvector4& v)
    {
        for (const Var& var : vars)
            if (var.name == name && var.offset < globalsData.size())
                CopyMemory(&globalsData[var.offset], &v, std::min<size_t>({ size_t(var.size), sizeof(v), globalsData.size() - var.offset }));
    }
};

// ---- the presenter -------------------------------------------------------------------------------------------

struct LayerState
{
    u32 revision{ ~0u };
    Texture picture;
    xr_vector<Texture> percents;
    std::unique_ptr<Source> source;
    Texture image; // a Shader layer's own texture where it is a picture
    std::unique_ptr<Program> program;
    const Texture* frame{}; // the source's frame of this pass
    bool silent{};
};

struct Frame
{
    VkCommandBuffer cmd{};
    VkFence fence{};
    // The image's release by the presentation engine, waited for on this thread: a queue that waited for it would
    // stop for good when the window is hidden before the engine lets the image go, and every wait for the device
    // (an overlay's present, an SDK) with it.
    VkFence acquired{};
    Arena arena;
    u64 serial{};
};

class Presenter
{
public:
    // shared with the main thread
    std::mutex lock;
    std::condition_variable wake;
    DaLoadingScene scene;
    u32 sceneVersion{};
    bool want{}; // shown
    bool quit{};
    bool ready{};
    bool failed{};
    // the window went and the swap chain with it, after a hide
    bool hiddenAck{ true };
    // a frame of this loading is on the window: until then the game draws the screen itself, so it shows at once
    std::atomic<bool> drawing{};
    // the thread is releasing what it made, or is gone; or it was left behind, stuck, and must touch nothing on return
    bool closing{};
    bool exited{};
    std::atomic<bool> abandoned{};
    std::atomic<bool> dead{};
    // when the thread last went round its loop: one that has not for a while is stuck in a call that does not come back
    std::atomic<ULONGLONG> aliveAt{};
    std::atomic<float> progress{ 0.f };
    HWND game{};
    string_path captureDir{};

private:
    std::thread m_thread;

    // the thread's own
    Gpu m_gpu;
    VkSurfaceKHR m_surface{};
    VkSurfaceFormatKHR m_format{};
    VkSwapchainKHR m_chain{};
    xr_vector<VkImage> m_images;
    xr_vector<VkImageView> m_views;
    xr_vector<VkSemaphore> m_rendered;
    bool m_copyable{};
    bool m_stale{};
    Frame m_frames[kFrames];
    // acquire fences the presentation engine never signalled, released with the device's objects
    std::vector<VkFence> m_strayAcquires;
    u32 m_slot{};
    VkSampler m_clamp{}, m_wrap{}, m_point{};
    VkShaderModule m_vs{};
    std::vector<gs::Signature> m_vsOutputs;
    std::unique_ptr<Program> m_picture;
    Texture m_blank;
    Buffer m_readback;
    IWICImagingFactory* m_wic{};
    bool m_mf{};
    bool m_com{};
    HWND m_window{};
    RECT m_rect{};
    // the swap chain's size, and the client area it was made for
    u32 m_width{}, m_height{};
    u32 m_clientW{}, m_clientH{};
    DaLoadingScene m_scene;
    u32 m_version{ ~0u };
    std::unordered_map<u32, LayerState> m_layers;
    bool m_shown{};
    float m_eased{};
    u32 m_easedAt{};
    u32 m_opened{};
    // the frames of a loading: how many, the longest wait between two
    u32 m_frameCount{}, m_lastFrame{}, m_longest{}, m_slow{}, m_firstFrame{};
    // the longest wait for an image's release, and the images never released
    u32 m_acquireLongest{}, m_unreleased{};
    // a video's sound fading out after the window went
    u32 m_fadeFrom{};
    // loading_screen_capture: frames of its own saved four times a second, for the QA of what the game cannot
    // capture (its r__capture takes its own frames)
    u32 m_captured{}, m_capturedAt{};

public:
    // The thread makes its window, its pipelines and Media Foundation by itself: the game waits for none of it, and
    // draws its loading screen itself until the presenter is ready.
    void start()
    {
        aliveAt.store(GetTickCount64());
        m_thread = std::thread([this] {
            run();
            {
                std::lock_guard guard(lock);
                exited = true;
            }
            wake.notify_all();
        });
    }

    // A thread stuck in a call that never comes back is left behind: the game does not wait for its loading screen.
    void stop()
    {
        if (!m_thread.joinable())
            return;
        {
            std::unique_lock guard(lock);
            quit = true;
            wake.notify_all();
            abandoned = !wake.wait_for(guard, std::chrono::seconds(kStopSeconds), [&] { return closing || exited; });
        }
        if (!abandoned)
            m_thread.join();
        else
        {
            Msg("! [loading] the loading screen's own thread did not end in %u s: it is left behind", kStopSeconds);
            m_thread.detach();
        }
    }

    bool alive() const
    {
        const ULONGLONG at = aliveAt.load(std::memory_order_relaxed);
        const ULONGLONG now = GetTickCount64();
        return now < at || now - at < kAliveMs;
    }
    static constexpr ULONGLONG kAliveMs = 2000;
    // longer than any of the thread's own bounded waits (5 s for a fence)
    static constexpr u32 kStopSeconds = 8;

private:
    static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        switch (msg)
        {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_SETCURSOR: SetCursor(nullptr); return TRUE;
        case WM_ERASEBKGND: return 1;
        default: return DefWindowProcW(hwnd, msg, wp, lp);
        }
    }

    Api& vk() { return m_gpu.vk; }

    bool fail(pcstr what, VkResult result = VK_SUCCESS)
    {
        if (result != VK_SUCCESS)
            Msg("! [loading] the loading screen's presenter: %s failed (%s)", what, ResultText(result));
        else
            Msg("! [loading] the loading screen's presenter: %s", what);
        return false;
    }

    // ---- start-up ------------------------------------------------------------------------------------------

    bool init_window()
    {
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.lpfnWndProc = window_proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        // A class of its own: the DirectX renderers' presenter registers another procedure under its name.
        wc.lpszClassName = L"GrizzlyLoadingScreenVulkan";
        wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        RegisterClassExW(&wc);
        // Not owned by the game's window: an owner on another thread would tie this thread's messages to that
        // one's, the very wait this window is there to avoid.
        m_window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, 0, 0, 16, 16, nullptr,
            nullptr, wc.hInstance, nullptr);
        return m_window != nullptr;
    }

    bool init_vulkan()
    {
        // The renderer's device: a second one in the process broke an overlay's hook of the presents (RivaTuner
        // Statistics Server crashed the driver presenting this window's frames on a device of its own).
        impl::LoadingDeviceInfo shared;
        if (!impl::GetLoadingDevice(shared))
            return fail("the renderer's device is not available");
        if (!shared.pushDescriptors)
            return fail(VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME);
        // A table of its own over the loader's entry points: the renderer's carries an SDK's swap chain calls.
        vk().vkGetInstanceProcAddr = impl::g_vk.vkGetInstanceProcAddr;
#define GVK_LOADING_GLOBAL(name) vk().name = reinterpret_cast<PFN_##name>(vk().vkGetInstanceProcAddr(nullptr, #name));
        XRVK_GLOBAL_FUNCTIONS(GVK_LOADING_GLOBAL)
#undef GVK_LOADING_GLOBAL
        m_gpu.instance = static_cast<VkInstance>(shared.instance);
        m_gpu.physical = static_cast<VkPhysicalDevice>(shared.physicalDevice);
        m_gpu.family = shared.family;
        vk().LoadInstance(m_gpu.instance);

        VkWin32SurfaceCreateInfoKHR sci{ VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR };
        sci.hinstance = GetModuleHandleW(nullptr);
        sci.hwnd = m_window;
        VkResult result = VK_SUCCESS;
        if (!vk().vkCreateWin32SurfaceKHR || (result = vk().vkCreateWin32SurfaceKHR(m_gpu.instance, &sci, nullptr, &m_surface)) != VK_SUCCESS)
            return fail("vkCreateWin32SurfaceKHR", result);
        VkBool32 present = VK_FALSE;
        vk().vkGetPhysicalDeviceSurfaceSupportKHR(m_gpu.physical, m_gpu.family, m_surface, &present);
        if (!present)
            return fail("the renderer's queue does not present to the window");

        m_gpu.device = static_cast<VkDevice>(shared.device);
        m_gpu.queue = static_cast<VkQueue>(shared.queue);
        m_gpu.queueLock = shared.queueLock;
        m_gpu.quietLock = shared.quietLock;
        m_gpu.quietChanging = shared.quietChanging;
        m_gpu.swapChainGate = shared.swapChainGate;
        m_gpu.abandoned = &abandoned;
        m_gpu.bc = true;
        vk().LoadDevice(m_gpu.device);
        m_gpu.resetCommandBuffer = reinterpret_cast<PFN_vkResetCommandBuffer>(vk().vkGetDeviceProcAddr(m_gpu.device, "vkResetCommandBuffer"));
        m_gpu.cmdSetViewport = reinterpret_cast<PFN_vkCmdSetViewport>(vk().vkGetDeviceProcAddr(m_gpu.device, "vkCmdSetViewport"));
        m_gpu.cmdSetScissor = reinterpret_cast<PFN_vkCmdSetScissor>(vk().vkGetDeviceProcAddr(m_gpu.device, "vkCmdSetScissor"));
        if (!m_gpu.resetCommandBuffer || !m_gpu.cmdSetViewport || !m_gpu.cmdSetScissor)
            return fail("the device's functions");
        vk().vkGetPhysicalDeviceMemoryProperties(m_gpu.physical, &m_gpu.memory);
        VkPhysicalDeviceProperties dp;
        vk().vkGetPhysicalDeviceProperties(m_gpu.physical, &dp);
        m_gpu.uniformAlign = std::max<VkDeviceSize>(dp.limits.minUniformBufferOffsetAlignment, 16);

        // the window's format: 8-bit unsigned normalised, as the Direct3D presenter's swap chain
        u32 formats = 0;
        vk().vkGetPhysicalDeviceSurfaceFormatsKHR(m_gpu.physical, m_surface, &formats, nullptr);
        xr_vector<VkSurfaceFormatKHR> list(formats);
        vk().vkGetPhysicalDeviceSurfaceFormatsKHR(m_gpu.physical, m_surface, &formats, list.data());
        for (const VkFormat want : { VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM })
            for (const VkSurfaceFormatKHR& f : list)
                if (!m_format.format && f.format == want && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
                    m_format = f;
        if (!m_format.format)
            return fail("the window offers no 8-bit unsigned normalised format");

        VkCommandPoolCreateInfo pi{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
        pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pi.queueFamilyIndex = m_gpu.family;
        if ((result = vk().vkCreateCommandPool(m_gpu.device, &pi, nullptr, &m_gpu.pool)) != VK_SUCCESS)
            return fail("vkCreateCommandPool", result);
        VkCommandBuffer buffers[kFrames + 1];
        VkCommandBufferAllocateInfo ai{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
        ai.commandPool = m_gpu.pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = kFrames + 1;
        if ((result = vk().vkAllocateCommandBuffers(m_gpu.device, &ai, buffers)) != VK_SUCCESS)
            return fail("vkAllocateCommandBuffers", result);
        VkFenceCreateInfo fi{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
        fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        const VkFenceCreateInfo unsignaled{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
        for (u32 i = 0; i < kFrames; ++i)
        {
            m_frames[i].cmd = buffers[i];
            if (vk().vkCreateFence(m_gpu.device, &fi, nullptr, &m_frames[i].fence) != VK_SUCCESS ||
                vk().vkCreateFence(m_gpu.device, &unsignaled, nullptr, &m_frames[i].acquired) != VK_SUCCESS)
                return fail("a frame's fences");
        }
        m_gpu.setupCmd = buffers[kFrames];
        if (vk().vkCreateFence(m_gpu.device, &fi, nullptr, &m_gpu.setupFence) != VK_SUCCESS)
            return fail("the uploads' fence");

        m_clamp = make_sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
        m_wrap = make_sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT);
        m_point = make_sampler(VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
        if (!m_clamp || !m_wrap || !m_point)
            return fail("a sampler");

        // the quad and the picture
        std::vector<uint32_t> spirv;
        gs::Reflection vs;
        // The device may be going by the time a compile ends (a game closed at once, a stop that gave up waiting): the
        // thread parks before it makes anything more on it.
        if (!compile(quad_vs, xr_strlen(quad_vs), "loading_quad.vs", "vs_6_0", false, spirv, vs))
            return fail("the quad's vertex shader does not compile");
        m_gpu.park_if_abandoned();
        m_vsOutputs = vs.outputs;
        m_vs = make_module(spirv);
        gs::Reflection ps;
        if (!m_vs || !compile(picture_ps, xr_strlen(picture_ps), "loading_picture.ps", "ps_6_0", false, spirv, ps))
            return fail("the picture's pixel shader does not compile");
        m_gpu.park_if_abandoned();
        m_picture = make_program(spirv, ps, VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, {}, "loading_picture.ps");
        if (!m_picture)
            return fail("the picture's pipeline");

        // what a texture nothing gives reads: zero
        m_gpu.park_if_abandoned();
        const u32 zero = 0;
        if (!m_gpu.make_texture(1, 1, VK_FORMAT_R8G8B8A8_UNORM, 1, m_blank) || !m_gpu.upload_now(m_blank, &zero, 4, 1))
            return fail("the blank texture");
        m_gpu.finish_setup();
        return !m_gpu.lost;
    }

    bool init()
    {
        // A loading keeps every core busy: the screen's thread comes before its workers.
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        m_com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        if (!init_window() || !init_vulkan())
            return false;

        // Media Foundation where the system has it (a Windows N without its Media Feature Pack has not), with WIC to
        // take its frames: a video shows as its first frame drawn by the game then.
        if (mf.load() && SUCCEEDED(mf.startup(MediaFoundation::kVersion, MediaFoundation::kLite)))
        {
            m_mf = true;
            if (FAILED(CoCreateInstance(kWicFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_wic))))
                m_wic = nullptr;
        }
        return true;
    }

    void shutdown()
    {
        if (m_gpu.device)
            m_gpu.idle();
        clear_layers();
        destroy_chain();
        if (m_gpu.device)
        {
            m_gpu.idle();
            destroy_program(m_picture);
            m_gpu.destroy(m_blank);
            m_gpu.destroy(m_readback);
            for (Frame& f : m_frames)
            {
                m_gpu.destroy(f.arena.buffer);
                if (f.fence)
                    vk().vkDestroyFence(m_gpu.device, f.fence, nullptr);
                if (f.acquired)
                    vk().vkDestroyFence(m_gpu.device, f.acquired, nullptr);
                f = {};
            }
            m_gpu.destroy(m_gpu.setupArena.buffer);
            if (m_gpu.setupFence)
                vk().vkDestroyFence(m_gpu.device, m_gpu.setupFence, nullptr);
            if (m_gpu.pool)
                vk().vkDestroyCommandPool(m_gpu.device, m_gpu.pool, nullptr);
            for (VkSampler s : { m_clamp, m_wrap, m_point })
                if (s)
                    vk().vkDestroySampler(m_gpu.device, s, nullptr);
            if (m_vs)
                vk().vkDestroyShaderModule(m_gpu.device, m_vs, nullptr);
            for (VkFence stray : m_strayAcquires)
                vk().vkDestroyFence(m_gpu.device, stray, nullptr);
            m_strayAcquires.clear();
            m_gpu.collect(true);
            m_gpu.device = VK_NULL_HANDLE;
            m_gpu.queue = VK_NULL_HANDLE;
        }
        if (m_surface)
            vk().vkDestroySurfaceKHR(m_gpu.instance, m_surface, nullptr);
        m_surface = VK_NULL_HANDLE;
        m_gpu.instance = VK_NULL_HANDLE;
        if (m_window)
            DestroyWindow(m_window);
        m_window = nullptr;
        release(m_wic);
        if (m_mf)
            mf.shutdown();
        m_mf = false;
        if (m_com)
            CoUninitialize();
        m_com = false;
    }

    VkSampler make_sampler(VkFilter filter, VkSamplerAddressMode address)
    {
        VkSamplerCreateInfo si{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
        si.magFilter = si.minFilter = filter;
        si.mipmapMode = filter == VK_FILTER_LINEAR ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        si.addressModeU = si.addressModeV = si.addressModeW = address;
        si.maxLod = VK_LOD_CLAMP_NONE;
        VkSampler sampler = VK_NULL_HANDLE;
        vk().vkCreateSampler(m_gpu.device, &si, nullptr, &sampler);
        return sampler;
    }

    VkShaderModule make_module(const std::vector<uint32_t>& spirv)
    {
        VkShaderModuleCreateInfo mi{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
        mi.codeSize = spirv.size() * sizeof(uint32_t);
        mi.pCode = spirv.data();
        VkShaderModule module = VK_NULL_HANDLE;
        vk().vkCreateShaderModule(m_gpu.device, &mi, nullptr, &module);
        return module;
    }

    // A pixel shader with the quad: its inputs linked to the quad's outputs by semantic, its resources bound by name
    // as the game's shaders find theirs, the textures the .s names beside the static's own.
    std::unique_ptr<Program> make_program(std::vector<uint32_t>& spirv, const gs::Reflection& ps, VkBlendFactor src,
        VkBlendFactor dst, const std::unordered_map<std::string, std::string>& named, pcstr name)
    {
        if (ps.pushConstantBytes || ps.abilities)
        {
            Msg("! [loading] %s: the shader asks for what the loading screen's device does not give", name);
            return nullptr;
        }
        u32 spare = 0;
        for (const gs::Signature& s : m_vsOutputs)
            if (s.location != ~0u)
                spare = std::max(spare, s.location + s.locations);
        for (const gs::Signature& in : ps.inputs)
        {
            if (in.location == ~0u || !in.locationWord || in.locationWord >= spirv.size())
                continue;
            const auto out = std::find_if(m_vsOutputs.begin(), m_vsOutputs.end(),
                [&](const gs::Signature& o) { return o.location != ~0u && o.semantic == in.semantic && o.index == in.index; });
            // an input the quad does not write reads undefined values, as a missing element does in Direct3D
            spirv[in.locationWord] = out != m_vsOutputs.end() ? out->location : (spare += in.locations) - in.locations;
        }

        auto program = std::make_unique<Program>();
        xr_vector<VkDescriptorSetLayoutBinding> bindings;
        for (size_t i = 0; i < ps.resources.size(); ++i)
        {
            const gs::Resource& r = ps.resources[i];
            if (r.aliasOf >= 0)
                continue;
            Program::Slot slot{ r.binding, VK_DESCRIPTOR_TYPE_MAX_ENUM, Program::Role::Blank, 0, 0 };
            if (r.set != 0 || r.count != 1)
                slot.type = VK_DESCRIPTOR_TYPE_MAX_ENUM;
            else if (r.kind == gs::ResourceKind::ConstantBuffer)
            {
                const auto cb = std::find_if(ps.cbuffers.begin(), ps.cbuffers.end(), [&](const gs::ConstantBuffer& c) { return c.resource == i; });
                if (cb != ps.cbuffers.end())
                {
                    slot.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
                    slot.size = std::max(cb->size, 16u);
                    if (cb->name == "$Globals" && program->globalsData.empty())
                    {
                        slot.role = Program::Role::Globals;
                        program->globalsData.assign(slot.size, 0);
                        for (const gs::Member& m : cb->members)
                            if (m.parent < 0)
                                program->vars.push_back({ m.name.c_str(), m.offset, m.size });
                    }
                    else
                        slot.role = Program::Role::Zero;
                }
            }
            else if (r.kind == gs::ResourceKind::Texture && r.dimension == gs::Dimension::Texture2D)
            {
                slot.type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
                if (r.name == "s_base")
                    slot.role = Program::Role::Base;
                else if (const auto t = named.find(r.name); t != named.end())
                {
                    slot.role = Program::Role::Extra;
                    slot.index = u32(program->extras.size());
                    program->extras.emplace_back();
                    m_gpu.load_dds(t->second.c_str(), program->extras.back());
                }
            }
            else if (r.kind == gs::ResourceKind::Sampler)
            {
                // the game's samplers by name: smp_rtlinear clamps, smp_nofilter takes the nearest texel,
                // smp_base and smp_linear repeat
                slot.type = VK_DESCRIPTOR_TYPE_SAMPLER;
                slot.role = Program::Role::Sampler;
                slot.index = r.name == "smp_nofilter" ? 2 : (r.name == "smp_base" || r.name == "smp_linear") ? 1 : 0;
            }
            if (slot.type == VK_DESCRIPTOR_TYPE_MAX_ENUM)
            {
                Msg("! [loading] %s: the loading screen cannot give the shader its resource %s", name, r.name.c_str());
                destroy_program(program);
                return nullptr;
            }
            program->slots.push_back(slot);
            bindings.push_back({ slot.binding, slot.type, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
        }
        m_gpu.finish_setup();

        VkDescriptorSetLayoutCreateInfo li{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
        li.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
        li.bindingCount = u32(bindings.size());
        li.pBindings = bindings.data();
        const VkPushConstantRange range{ VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(QuadConstants) };
        VkPipelineLayoutCreateInfo pli{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
        pli.setLayoutCount = 1;
        pli.pSetLayouts = &program->setLayout;
        pli.pushConstantRangeCount = 1;
        pli.pPushConstantRanges = &range;
        program->ps = make_module(spirv);
        if (!program->ps || vk().vkCreateDescriptorSetLayout(m_gpu.device, &li, nullptr, &program->setLayout) != VK_SUCCESS ||
            vk().vkCreatePipelineLayout(m_gpu.device, &pli, nullptr, &program->layout) != VK_SUCCESS)
        {
            Msg("! [loading] %s: the shader's layout cannot be made", name);
            destroy_program(program);
            return nullptr;
        }

        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, m_vs, "main" };
        stages[1] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, program->ps,
            ps.entry.empty() ? "main" : ps.entry.c_str() };
        const VkPipelineVertexInputStateCreateInfo vi{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
        VkPipelineInputAssemblyStateCreateInfo ia{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
        VkPipelineViewportStateCreateInfo vp{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
        vp.viewportCount = vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{ VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.lineWidth = 1.f;
        VkPipelineMultisampleStateCreateInfo ms{ VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState ba{};
        ba.blendEnable = VK_TRUE;
        ba.srcColorBlendFactor = src;
        ba.dstColorBlendFactor = dst;
        ba.colorBlendOp = VK_BLEND_OP_ADD;
        ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        ba.alphaBlendOp = VK_BLEND_OP_ADD;
        ba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo cb{ VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
        cb.attachmentCount = 1;
        cb.pAttachments = &ba;
        const VkDynamicState dynamic[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
        VkPipelineDynamicStateCreateInfo ds{ VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
        ds.dynamicStateCount = u32(std::size(dynamic));
        ds.pDynamicStates = dynamic;
        VkPipelineRenderingCreateInfo ri{ VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
        ri.colorAttachmentCount = 1;
        ri.pColorAttachmentFormats = &m_format.format;
        VkGraphicsPipelineCreateInfo gi{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &ri };
        gi.stageCount = 2;
        gi.pStages = stages;
        gi.pVertexInputState = &vi;
        gi.pInputAssemblyState = &ia;
        gi.pViewportState = &vp;
        gi.pRasterizationState = &rs;
        gi.pMultisampleState = &ms;
        gi.pColorBlendState = &cb;
        gi.pDynamicState = &ds;
        gi.layout = program->layout;
        const VkResult result = vk().vkCreateGraphicsPipelines(m_gpu.device, VK_NULL_HANDLE, 1, &gi, nullptr, &program->pipeline);
        if (result != VK_SUCCESS)
        {
            Msg("! [loading] %s: vkCreateGraphicsPipelines failed (%s)", name, ResultText(result));
            destroy_program(program);
            return nullptr;
        }
        return program;
    }

    void destroy_program(std::unique_ptr<Program>& program)
    {
        if (!program)
            return;
        Program* p = program.release();
        for (Texture& t : p->extras)
            m_gpu.retire(t);
        m_gpu.retire([this, p] {
            if (p->pipeline)
                vk().vkDestroyPipeline(m_gpu.device, p->pipeline, nullptr);
            if (p->layout)
                vk().vkDestroyPipelineLayout(m_gpu.device, p->layout, nullptr);
            if (p->setLayout)
                vk().vkDestroyDescriptorSetLayout(m_gpu.device, p->setLayout, nullptr);
            if (p->ps)
                vk().vkDestroyShaderModule(m_gpu.device, p->ps, nullptr);
            delete p;
        });
    }

    // ---- the window over the game's -------------------------------------------------------------------------

    void place()
    {
        // the game's client area, where it is on the screen now
        RECT client;
        POINT origin{ 0, 0 };
        if (!game || !GetClientRect(game, &client) || !ClientToScreen(game, &origin))
            return;
        const RECT r{ origin.x, origin.y, origin.x + client.right, origin.y + client.bottom };
        const bool hidden = IsIconic(game) || !IsWindowVisible(game) || r.right <= r.left || r.bottom <= r.top;
        // Not on the screen, so not drawing: the game's own frames carry the screen until it is again.
        if (hidden)
        {
            drawing.store(false, std::memory_order_release);
            if (IsWindowVisible(m_window))
                ShowWindow(m_window, SW_HIDE);
            return;
        }

        const u32 w = u32(r.right - r.left), h = u32(r.bottom - r.top);
        // The surface takes the window's size: the window is sized before its swap chain is made for it.
        if (!m_chain || m_stale || w != m_clientW || h != m_clientH)
        {
            SetWindowPos(m_window, nullptr, r.left, r.top, int(w), int(h), SWP_NOACTIVATE | SWP_NOZORDER);
            resize(w, h);
        }
        if (!m_chain)
        {
            drawing.store(false, std::memory_order_release);
            if (IsWindowVisible(m_window))
                ShowWindow(m_window, SW_HIDE);
            return;
        }

        // Right over the game's window and no higher, so another program the player went to stays over both.
        HWND above = GetWindow(game, GW_HWNDPREV);
        if (above == m_window)
            above = GetWindow(m_window, GW_HWNDPREV);
        if (above && (GetWindowLongW(above, GWL_EXSTYLE) & WS_EX_TOPMOST))
            above = HWND_TOP;
        const bool moved = memcmp(&r, &m_rect, sizeof(r)) != 0;
        if (moved || !IsWindowVisible(m_window) || GetWindow(game, GW_HWNDPREV) != m_window)
        {
            SetWindowPos(m_window, above ? above : HWND_TOP, r.left, r.top, int(w), int(h), SWP_NOACTIVATE | SWP_SHOWWINDOW);
            m_rect = r;
        }
    }

    void destroy_views()
    {
        for (VkImageView v : m_views)
            vk().vkDestroyImageView(m_gpu.device, v, nullptr);
        for (VkSemaphore s : m_rendered)
            vk().vkDestroySemaphore(m_gpu.device, s, nullptr);
        m_views.clear();
        m_rendered.clear();
        m_images.clear();
    }

    void destroy_chain()
    {
        if (!m_gpu.device)
            return;
        m_gpu.idle();
        destroy_views();
        if (m_chain)
        {
            const auto gate = m_gpu.gate();
            vk().vkDestroySwapchainKHR(m_gpu.device, m_chain, nullptr);
        }
        m_chain = VK_NULL_HANDLE;
        m_width = m_height = m_clientW = m_clientH = 0;
        m_stale = false;
    }

    void resize(u32 w, u32 h)
    {
        m_gpu.idle();
        destroy_views();
        VkSurfaceCapabilitiesKHR caps{};
        VkResult result = vk().vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_gpu.physical, m_surface, &caps);
        VkExtent2D extent{ w, h };
        if (caps.currentExtent.width != ~0u)
            extent = caps.currentExtent;
        const VkSwapchainKHR old = m_chain;
        m_chain = VK_NULL_HANDLE;
        m_clientW = w;
        m_clientH = h;
        m_stale = false;
        if (result == VK_SUCCESS && extent.width && extent.height)
        {
            VkSwapchainCreateInfoKHR ci{ VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
            ci.surface = m_surface;
            ci.minImageCount = std::max(caps.minImageCount, 2u);
            if (caps.maxImageCount)
                ci.minImageCount = std::min(ci.minImageCount, caps.maxImageCount);
            ci.imageFormat = m_format.format;
            ci.imageColorSpace = m_format.colorSpace;
            ci.imageExtent = extent;
            ci.imageArrayLayers = 1;
            m_copyable = (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
            ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | (m_copyable ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0);
            ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
            ci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                                                                                                   : caps.currentTransform;
            ci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
            for (const VkCompositeAlphaFlagBitsKHR a : { VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
                     VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR })
                if (caps.supportedCompositeAlpha & a)
                {
                    ci.compositeAlpha = a;
                    break;
                }
            // vertical sync, as Present(1, 0)
            ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
            ci.clipped = VK_TRUE;
            ci.oldSwapchain = old;
            const auto gate = m_gpu.gate();
            result = vk().vkCreateSwapchainKHR(m_gpu.device, &ci, nullptr, &m_chain);
            if (result != VK_SUCCESS)
            {
                // a window with no swap chain would hide the game's: the backend ends
                Msg("! [loading] vkCreateSwapchainKHR failed (%s)", ResultText(result));
                m_gpu.lost = true;
                m_chain = VK_NULL_HANDLE;
            }
        }
        if (old)
        {
            const auto gate = m_gpu.gate();
            vk().vkDestroySwapchainKHR(m_gpu.device, old, nullptr);
        }
        if (!m_chain)
            return;
        u32 count = 0;
        {
            const auto gate = m_gpu.gate();
            vk().vkGetSwapchainImagesKHR(m_gpu.device, m_chain, &count, nullptr);
            m_images.resize(count);
            vk().vkGetSwapchainImagesKHR(m_gpu.device, m_chain, &count, m_images.data());
        }
        const VkSemaphoreCreateInfo si{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        for (VkImage image : m_images)
        {
            VkImageViewCreateInfo vi{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
            vi.image = image;
            vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vi.format = m_format.format;
            vi.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
            VkImageView view = VK_NULL_HANDLE;
            VkSemaphore rendered = VK_NULL_HANDLE;
            vk().vkCreateImageView(m_gpu.device, &vi, nullptr, &view);
            vk().vkCreateSemaphore(m_gpu.device, &si, nullptr, &rendered);
            m_views.push_back(view);
            m_rendered.push_back(rendered);
        }
        m_width = extent.width;
        m_height = extent.height;
    }

    // ---- the layers ---------------------------------------------------------------------------------------

    float volume() const { return da_loading_presenter_volume(); }

    void clear_layers()
    {
        for (auto& [id, state] : m_layers)
            drop(state);
        m_layers.clear();
    }

    void drop(LayerState& state)
    {
        m_gpu.retire(state.picture);
        for (Texture& p : state.percents)
            m_gpu.retire(p);
        state.percents.clear();
        state.source.reset();
        m_gpu.retire(state.image);
        destroy_program(state.program);
        state.frame = nullptr;
        state.revision = ~0u;
    }

    std::unique_ptr<Source> open_source(pcstr texture, float vol)
    {
        string_path fn;
        switch (da_media_resolve(texture, fn))
        {
        case DaMediaKind::Video:
        {
            if (!m_mf || !m_wic)
                return nullptr;
            auto video = std::make_unique<VideoSource>(m_gpu, m_wic);
            if (video->open(fn, vol))
                return video;
            Msg("! [loading] %s: Media Foundation cannot play this video", fn);
            return nullptr;
        }
        case DaMediaKind::Gif:
            if (CDaMediaSource* gif = CDaMediaSource::Open(DaMediaKind::Gif, fn))
                return std::make_unique<GifSource>(m_gpu, gif);
            return nullptr;
        case DaMediaKind::Theora:
        {
            auto* theora = xr_new<CTheoraSurface>();
            if (!theora->Load(fn))
            {
                xr_delete(theora);
                return nullptr;
            }
            theora->DecodeToColour();
            theora->Play(true, da_media_time());
            return std::make_unique<TheoraSource>(m_gpu, theora);
        }
        default: return nullptr;
        }
    }

    // a static's shader from its .s and .ps: the pixel shader, the blend, the other textures and the samplers
    std::unique_ptr<Program> build(pcstr shader)
    {
        string_path script;
        strconcat(script, "r3\\", shader, ".s");
        IReader* file = FS.r_open("$game_shaders$", script);
        if (!file)
        {
            Msg("! [loading] %s: no shaders\\r3\\%s.s", shader, shader);
            return nullptr;
        }
        const std::string text(static_cast<pcstr>(file->pointer()), file->length());
        FS.r_close(file);

        std::smatch m;
        if (!std::regex_search(text, m, std::regex(R"re(begin\s*\(\s*"[^"]*"\s*,\s*"([^"]+)")re")))
            return nullptr;
        const xr_string psName = m[1].str().c_str();
        VkBlendFactor src = VK_BLEND_FACTOR_SRC_ALPHA, dst = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        if (std::regex_search(text, m, std::regex(R"re(blend\s*\(\s*(true|false)\s*,\s*blend\.(\w+)\s*,\s*blend\.(\w+))re")))
        {
            if (m[1] == "false")
                src = VK_BLEND_FACTOR_ONE, dst = VK_BLEND_FACTOR_ZERO;
            else
            {
                src = blend_factor(m[2].str().c_str(), src);
                dst = blend_factor(m[3].str().c_str(), dst);
            }
        }

        string_path ps;
        strconcat(ps, "r3\\", psName.c_str(), ".ps");
        IReader* source = FS.r_open("$game_shaders$", ps);
        if (!source)
            return nullptr;
        const xr_string code(static_cast<pcstr>(source->pointer()), source->length());
        FS.r_close(source);
        // named by its leaf, so its includes resolve from the shaders' folder
        string_path leaf;
        strconcat(leaf, psName.c_str(), ".ps");
        std::vector<uint32_t> spirv;
        gs::Reflection reflection;
        if (!compile(code.c_str(), code.size(), leaf, "ps_6_0", true, spirv, reflection))
            return nullptr;

        // the textures the .s names besides the static's: name -> texture
        std::unordered_map<std::string, std::string> named;
        static const std::regex texture_line(R"re(dx10texture\s*\(\s*"(\w+)"\s*,\s*"([^"]+)")re");
        for (auto it = std::sregex_iterator(text.begin(), text.end(), texture_line); it != std::sregex_iterator(); ++it)
            named[(*it)[1].str()] = (*it)[2].str();
        return make_program(spirv, reflection, src, dst, named, ps);
    }

    void prepare(const DaLoadingLayer& layer, LayerState& state)
    {
        if (state.revision == layer.revision)
            return;
        const bool sameItem = state.revision != ~0u;
        state.revision = layer.revision;
        state.silent = layer.silent;
        const u32 w = u32(std::max(layer.rect.right - layer.rect.left, 0)), h = u32(std::max(layer.rect.bottom - layer.rect.top, 0));
        if (layer.pixels && w && h && layer.pixels->size() >= size_t(w) * h &&
            m_gpu.make_texture(w, h, VK_FORMAT_R8G8B8A8_UNORM, 1, state.picture))
            m_gpu.upload_now(state.picture, layer.pixels->data(), w * 4, h);
        if (layer.kind == DaLoadingLayer::Kind::Percent && layer.percents)
        {
            for (Texture& p : state.percents)
                m_gpu.retire(p);
            state.percents.resize(layer.percents->size());
            for (size_t i = 0; i < layer.percents->size(); ++i)
                if (const DaPicture& p = (*layer.percents)[i]; p && w && h && p->size() >= size_t(w) * h &&
                    m_gpu.make_texture(w, h, VK_FORMAT_R8G8B8A8_UNORM, 1, state.percents[i]))
                    m_gpu.upload_now(state.percents[i], p->data(), w * 4, h);
        }
        // a video, a GIF, a shader are made once per item: a new picture of the same item is its fallback
        if (!sameItem && (layer.kind == DaLoadingLayer::Kind::Media || layer.kind == DaLoadingLayer::Kind::Shader))
        {
            state.source = open_source(layer.texture.c_str(), layer.silent ? 0.f : volume());
            if (layer.kind == DaLoadingLayer::Kind::Shader)
            {
                state.program = build(layer.shader.c_str());
                if (!state.source)
                    m_gpu.load_dds(layer.texture.c_str(), state.image);
            }
        }
        m_gpu.finish_setup();
    }

    // ---- drawing ------------------------------------------------------------------------------------------

    void scissor(VkCommandBuffer cmd, const Irect& r)
    {
        const int l = std::clamp(r.left, 0, int(m_width)), t = std::clamp(r.top, 0, int(m_height));
        const int rr = std::clamp(r.right, l, int(m_width)), b = std::clamp(r.bottom, t, int(m_height));
        const VkRect2D rect{ { l, t }, { u32(rr - l), u32(b - t) } };
        m_gpu.cmdSetScissor(cmd, 0, 1, &rect);
    }

    void draw_quad(VkCommandBuffer cmd, const Fvector4& rect, const Fvector4& uv, const Fvector4& color, const Texture* base,
        Program* p = nullptr)
    {
        if (!p)
            p = m_picture.get();
        const QuadConstants q{ rect, uv, color, { float(m_width), float(m_height), 1.f / float(m_width), 1.f / float(m_height) } };
        VkWriteDescriptorSet writes[24];
        VkDescriptorImageInfo images[24];
        VkDescriptorBufferInfo buffers[24];
        u32 n = 0;
        for (const Program::Slot& slot : p->slots)
        {
            if (n == std::size(writes))
                break;
            VkWriteDescriptorSet& w = writes[n];
            w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
            w.dstBinding = slot.binding;
            w.descriptorCount = 1;
            w.descriptorType = slot.type;
            images[n] = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
            switch (slot.role)
            {
            case Program::Role::Base: images[n].imageView = (base && *base ? base : &m_blank)->view; break;
            case Program::Role::Extra:
            {
                const Texture& t = p->extras[slot.index];
                images[n].imageView = (t ? t : m_blank).view;
                break;
            }
            case Program::Role::Blank: images[n].imageView = m_blank.view; break;
            case Program::Role::Sampler: images[n].sampler = slot.index == 2 ? m_point : slot.index == 1 ? m_wrap : m_clamp; break;
            case Program::Role::Globals:
            case Program::Role::Zero:
            {
                Span s;
                if (!m_gpu.alloc(*m_gpu.frameArena, slot.size, m_gpu.uniformAlign, s))
                    return;
                if (slot.role == Program::Role::Globals)
                    CopyMemory(s.data, p->globalsData.data(), std::min<size_t>(slot.size, p->globalsData.size()));
                else
                    ZeroMemory(s.data, slot.size);
                buffers[n] = { s.buffer, s.offset, slot.size };
                w.pBufferInfo = &buffers[n];
                break;
            }
            }
            if (!w.pBufferInfo)
                w.pImageInfo = &images[n];
            ++n;
        }
        vk().vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p->pipeline);
        if (n)
            vk().vkCmdPushDescriptorSetKHR(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p->layout, 0, n, writes);
        vk().vkCmdPushConstants(cmd, p->layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(q), &q);
        vk().vkCmdDraw(cmd, 4, 1, 0, 0);
    }

    void draw_layer(VkCommandBuffer cmd, const DaLoadingLayer& layer, LayerState& state, u32 time)
    {
        const Fvector4 rect{ float(layer.rect.left), float(layer.rect.top), float(layer.rect.right), float(layer.rect.bottom) };
        const Fvector4 whole{ 0.f, 0.f, 1.f, 1.f };
        const Fvector4 white{ 1.f, 1.f, 1.f, 1.f };
        Irect screen;
        screen.set(0, 0, int(m_width), int(m_height));
        scissor(cmd, screen);
        switch (layer.kind)
        {
        case DaLoadingLayer::Kind::Picture:
            if (state.picture)
                draw_quad(cmd, rect, whole, white, &state.picture);
            break;

        case DaLoadingLayer::Kind::Media:
            if (state.frame)
                draw_quad(cmd, rect, layer.uv, rgba(layer.color), state.frame);
            else if (state.picture)
                draw_quad(cmd, rect, whole, white, &state.picture);
            break;

        case DaLoadingLayer::Kind::Shader:
        {
            const Texture* base = state.source ? state.frame : &state.image;
            Program* p = state.program.get();
            if (!p)
            {
                if (state.picture)
                    draw_quad(cmd, rect, whole, white, &state.picture);
                break;
            }
            // the constants the game gives the interface's shaders (da_media.h)
            const float seconds = float(time % 3600000) * 0.001f;
            p->set("xms_ui_time", { seconds, float(time - m_opened) * 0.001f, 1.f / 60.f, 0.f });
            p->set("xms_ui_rect", rect);
            p->set("xms_ui_uv", layer.uv);
            p->set("xms_ui_cursor", { 0.f, 0.f, 0.f, 0.f });
            p->set("xms_ui_progress", { m_eased, progress.load(std::memory_order_relaxed), 0.f, 0.f });
            p->set("screen_res", { float(m_width), float(m_height), 1.f / float(m_width), 1.f / float(m_height) });
            p->set("timers", { seconds, seconds * 10.f, seconds / 10.f, std::sin(seconds) });
            draw_quad(cmd, rect, layer.uv, rgba(layer.color), base, p);
            break;
        }

        case DaLoadingLayer::Kind::Fill:
        {
            if (!state.picture)
                break;
            // cut the way CUIProgressBar::Draw cuts it, from the fill's corner, by the bar's size
            const float bw = layer.bar.width(), bh = layer.bar.height();
            const bool across = layer.orient == 0 || layer.orient == 2 || layer.orient == 4;
            const float len = (across ? bw : bh) * m_eased;
            if (len <= 0.f)
                break;
            Frect cut;
            switch (layer.orient)
            {
            case 1: cut.set(0, bh - len, bw, bh); break;
            case 2: cut.set(bw - len * 1.01f, 0, bw, bh); break;
            case 3: cut.set(0, 0, bw, len); break;
            case 4: cut.set(bw / 2.f - len, 0, bw / 2.f + len, bh); break;
            case 5: cut.set(0, bh / 2.f - len, bw, bh / 2.f + len); break;
            default: cut.set(0, 0, len, bh); break;
            }
            cut.add(rect.x, rect.y);
            Irect clip;
            clip.set(iFloor(cut.x1 + 0.5f), iFloor(cut.y1 + 0.5f), iFloor(cut.x2 + 0.5f), iFloor(cut.y2 + 0.5f));
            scissor(cmd, clip);
            Fvector4 tint = white;
            if (layer.tinted)
            {
                Fcolor c;
                if (layer.tint_middle)
                    c.lerp(layer.tint_min, layer.tint_mid, layer.tint_max, m_eased);
                else
                    c.lerp(layer.tint_min, layer.tint_max, m_eased);
                tint = { c.r, c.g, c.b, c.a };
            }
            draw_quad(cmd, rect, whole, tint, &state.picture);
            break;
        }

        case DaLoadingLayer::Kind::Percent:
        {
            const size_t i = size_t(std::clamp(iFloor(m_eased * 100.f + 0.5f), 0, 100));
            if (i < state.percents.size() && state.percents[i])
                draw_quad(cmd, rect, whole, white, &state.percents[i]);
            break;
        }
        }
    }

    void image_barrier(VkCommandBuffer cmd, VkImage image, VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
        VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess, VkImageLayout from, VkImageLayout to)
    {
        VkImageMemoryBarrier2 b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
        b.srcStageMask = srcStage;
        b.srcAccessMask = srcAccess;
        b.dstStageMask = dstStage;
        b.dstAccessMask = dstAccess;
        b.oldLayout = from;
        b.newLayout = to;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image;
        b.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
        dep.imageMemoryBarrierCount = 1;
        dep.pImageMemoryBarriers = &b;
        vk().vkCmdPipelineBarrier2(cmd, &dep);
    }

    bool capture_due(u32 time) const
    {
        return psLoadingScreenCapture && captureDir[0] && m_copyable && (!m_captured || time - m_capturedAt >= 250);
    }

    // the frame read back after its fence: uncompressed 32-bit TGA, top row first
    void capture_write(u32 time)
    {
        string_path fn;
        xr_sprintf(fn, "%sframe_%03u.tga", captureDir, m_captured);
        FILE* f = nullptr;
        if (!fopen_s(&f, fn, "wb") && f)
        {
            u8 header[18]{};
            header[2] = 2;
            header[12] = u8(m_width & 0xFF), header[13] = u8(m_width >> 8);
            header[14] = u8(m_height & 0xFF), header[15] = u8(m_height >> 8);
            header[16] = 32;
            header[17] = 0x28;
            fwrite(header, 1, sizeof(header), f);
            const bool rgba = m_format.format == VK_FORMAT_R8G8B8A8_UNORM;
            xr_vector<u8> row(size_t(m_width) * 4);
            for (u32 y = 0; y < m_height; ++y)
            {
                CopyMemory(row.data(), m_readback.mapped + size_t(y) * m_width * 4, row.size());
                if (rgba)
                    for (size_t x = 0; x < row.size(); x += 4)
                        std::swap(row[x], row[x + 2]);
                fwrite(row.data(), 1, row.size(), f);
            }
            fclose(f);
        }
        m_capturedAt = time;
        if (++m_captured >= u32(psLoadingScreenCapture))
            m_captured = 0, psLoadingScreenCapture = 0;
    }

    bool wait_frame(Frame& f)
    {
        m_gpu.park_if_abandoned();
        const VkResult result = vk().vkWaitForFences(m_gpu.device, 1, &f.fence, VK_TRUE, 5'000'000'000ull);
        if (result != VK_SUCCESS)
        {
            m_gpu.check(result == VK_TIMEOUT ? VK_ERROR_DEVICE_LOST : result, "a frame's fence");
            return false;
        }
        m_gpu.completed = std::max(m_gpu.completed, f.serial);
        return true;
    }

    void render(u32 time)
    {
        if (!m_chain || m_stale)
            return;
        Frame& f = m_frames[m_slot];
        if (!wait_frame(f))
            return;
        m_gpu.collect(false);

        u32 index = 0;
        vk().vkResetFences(m_gpu.device, 1, &f.acquired);
        VkResult result = vk().vkAcquireNextImageKHR(m_gpu.device, m_chain, 100'000'000ull, VK_NULL_HANDLE, f.acquired, &index);
        if (result == VK_ERROR_OUT_OF_DATE_KHR)
        {
            m_stale = true;
            return;
        }
        if (result == VK_TIMEOUT || result == VK_NOT_READY)
            return;
        if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
        {
            m_gpu.check(result == VK_ERROR_SURFACE_LOST_KHR ? VK_ERROR_DEVICE_LOST : result, "vkAcquireNextImageKHR");
            return;
        }
        const bool suboptimal = result == VK_SUBOPTIMAL_KHR;
        // An image the engine does not let go of: its fence is put aside, still pending, and the chain made again.
        const auto acquireFrom = std::chrono::steady_clock::now();
        const VkResult released = vk().vkWaitForFences(m_gpu.device, 1, &f.acquired, VK_TRUE, 500'000'000ull);
        m_acquireLongest = std::max(m_acquireLongest, u32(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                              std::chrono::steady_clock::now() - acquireFrom).count()));
        if (released != VK_SUCCESS)
        {
            ++m_unreleased;
            m_strayAcquires.push_back(f.acquired);
            const VkFenceCreateInfo unsignaled{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
            m_stale = true;
            if (vk().vkCreateFence(m_gpu.device, &unsignaled, nullptr, &f.acquired) != VK_SUCCESS)
            {
                f.acquired = VK_NULL_HANDLE;
                die();
            }
            return;
        }

        // progress eases after each step: half the way in about a tenth of a second
        const float dt = std::min(float(time - m_easedAt) * 0.001f, 0.25f);
        m_easedAt = time;
        m_eased += (progress.load(std::memory_order_relaxed) - m_eased) * (1.f - std::exp(-dt * 7.f));

        vk().vkResetFences(m_gpu.device, 1, &f.fence);
        m_gpu.resetCommandBuffer(f.cmd, 0);
        VkCommandBufferBeginInfo bi{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vk().vkBeginCommandBuffer(f.cmd, &bi);
        f.arena.used = 0;
        m_gpu.frameCmd = f.cmd;
        m_gpu.frameArena = &f.arena;

        // what moves, brought to the time before the pass that draws it
        for (const DaLoadingLayer& layer : m_scene)
        {
            LayerState& state = m_layers[layer.id];
            state.frame = (layer.kind == DaLoadingLayer::Kind::Media || layer.kind == DaLoadingLayer::Kind::Shader) && state.source
                ? state.source->frame(time)
                : nullptr;
        }

        const VkImage image = m_images[index];
        image_barrier(f.cmd, image, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkRenderingAttachmentInfo color{ VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
        color.imageView = m_views[index];
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color.clearValue.color = { { 0.f, 0.f, 0.f, 1.f } };
        VkRenderingInfo ri{ VK_STRUCTURE_TYPE_RENDERING_INFO };
        ri.renderArea = { { 0, 0 }, { m_width, m_height } };
        ri.layerCount = 1;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &color;
        vk().vkCmdBeginRendering(f.cmd, &ri);
        const VkViewport viewport{ 0.f, 0.f, float(m_width), float(m_height), 0.f, 1.f };
        m_gpu.cmdSetViewport(f.cmd, 0, 1, &viewport);

        // The game laid out its screen at its own size; this window follows the client area, which is that size
        // but for a moment of a resize.
        for (const DaLoadingLayer& layer : m_scene)
            draw_layer(f.cmd, layer, m_layers[layer.id], time);
        vk().vkCmdEndRendering(f.cmd);

        const bool capture = capture_due(time) &&
            (m_readback.size >= VkDeviceSize(m_width) * m_height * 4 ||
                (m_gpu.destroy(m_readback), m_gpu.make_buffer(VkDeviceSize(m_width) * m_height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, m_readback, true)));
        if (capture)
        {
            image_barrier(f.cmd, image, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            VkBufferImageCopy region{};
            region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
            region.imageExtent = { m_width, m_height, 1 };
            vk().vkCmdCopyImageToBuffer(f.cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m_readback.buffer, 1, &region);
            image_barrier(f.cmd, image, VK_PIPELINE_STAGE_2_COPY_BIT, 0, VK_PIPELINE_STAGE_2_NONE, 0, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        }
        else
            image_barrier(f.cmd, image, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_NONE, 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        vk().vkEndCommandBuffer(f.cmd);
        m_gpu.frameCmd = VK_NULL_HANDLE;
        m_gpu.frameArena = nullptr;

        VkSemaphoreSubmitInfo signal{ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
        signal.semaphore = m_rendered[index];
        signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        VkCommandBufferSubmitInfo cb{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
        cb.commandBuffer = f.cmd;
        VkSubmitInfo2 si{ VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
        si.commandBufferInfoCount = 1;
        si.pCommandBufferInfos = &cb;
        si.signalSemaphoreInfoCount = 1;
        si.pSignalSemaphoreInfos = &signal;
        {
            const auto held = m_gpu.hold();
            result = vk().vkQueueSubmit2(m_gpu.queue, 1, &si, f.fence);
        }
        if (result != VK_SUCCESS)
        {
            m_gpu.check(result, "vkQueueSubmit2");
            return;
        }
        f.serial = ++m_gpu.submitted;

        VkPresentInfoKHR pi{ VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &m_rendered[index];
        pi.swapchainCount = 1;
        pi.pSwapchains = &m_chain;
        pi.pImageIndices = &index;
        {
            const auto held = m_gpu.hold();
            const auto gate = m_gpu.gate();
            result = vk().vkQueuePresentKHR(m_gpu.queue, &pi);
        }
        if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR || suboptimal)
            m_stale = true;
        else if (result != VK_SUCCESS)
            m_gpu.check(result == VK_ERROR_SURFACE_LOST_KHR ? VK_ERROR_DEVICE_LOST : result, "vkQueuePresentKHR");
        m_slot = (m_slot + 1) % kFrames;
        if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR)
            drawing.store(true, std::memory_order_release);

        if (capture && wait_frame(f))
            capture_write(time);

        const float vol = volume();
        for (auto& [id, state] : m_layers)
            if (state.source)
                state.source->volume(state.silent ? 0.f : vol);

        // the game is loading, not frozen: the main thread is busy behind this screen
        da_watchdog_beat();

        // the proof of it in the log: the longest wait between two frames of a loading, and how many waited long
        if (m_frameCount++)
        {
            m_longest = std::max(m_longest, time - m_lastFrame);
            m_slow += time - m_lastFrame > 50;
        }
        else
            m_firstFrame = time - m_opened;
        m_lastFrame = time;
    }

    void pump()
    {
        MSG msg;
        while (PeekMessageW(&msg, m_window, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    // The window goes, and the swap chain with it, before the game is told so.
    void hide_window()
    {
        drawing.store(false, std::memory_order_release);
        if (m_window)
            ShowWindow(m_window, SW_HIDE);
        destroy_chain();
        {
            std::lock_guard guard(lock);
            hiddenAck = true;
        }
        wake.notify_all();
    }

    // A lost device ends the backend: the game draws its loading screens itself from now on.
    void die()
    {
        m_gpu.park_if_abandoned();
        dead.store(true);
        drawing.store(false, std::memory_order_release);
        if (m_window)
            ShowWindow(m_window, SW_HIDE);
        clear_layers();
        {
            std::lock_guard guard(lock);
            hiddenAck = true;
        }
        wake.notify_all();
    }

    void run()
    {
        const auto began = std::chrono::steady_clock::now();
        const bool ok = init();
        {
            std::lock_guard guard(lock);
            failed = !ok;
            ready = ok;
            if (!ok)
                dead = true;
        }
        wake.notify_all();
        if (!ok)
        {
            Msg("! [loading] the loading screen's presenter is not available: the game draws its loading screens between its steps");
            shutdown();
            return;
        }
        Msg("* [loading] the loading screen's presenter is ready in %lld ms",
            static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count()));

        da_watchdog_watch("loading screen presenter");
        while (true)
        {
            m_gpu.park_if_abandoned();
            aliveAt.store(GetTickCount64(), std::memory_order_relaxed);
            bool shown;
            {
                std::unique_lock guard(lock);
                const bool active = (m_shown || m_fadeFrom) && !dead.load();
                wake.wait_for(guard, std::chrono::milliseconds(active ? 0 : 50),
                    [&] { return quit || (!dead.load() && (want != m_shown || sceneVersion != m_version)); });
                if (quit)
                    break;
                if (dead.load())
                    continue;
                if (sceneVersion != m_version)
                {
                    m_scene = scene;
                    m_version = sceneVersion;
                }
                shown = want;
                if (shown && !m_shown)
                    hiddenAck = false;
            }
            pump();
            const u32 now = da_media_time();

            if (shown && !m_shown)
            {
                // a loading of its own: nothing of the one before
                m_shown = true;
                m_fadeFrom = 0;
                clear_layers();
                m_opened = m_easedAt = now;
                m_eased = progress.load(std::memory_order_relaxed);
                m_frameCount = m_longest = m_slow = m_acquireLongest = m_unreleased = m_firstFrame = 0;
            }
            else if (!shown && m_shown)
            {
                m_shown = false;
                hide_window();
                Msg("* [loading] its own thread drew %u frame(s), the first %u ms after it was asked for; the longest wait "
                    "between two %u ms, %u over 50 ms; an image waited for at most %u ms, %u never released", m_frameCount,
                    m_firstFrame, m_longest, m_slow, m_acquireLongest, m_unreleased);
                m_fadeFrom = now;
            }

            if (m_shown)
            {
                for (const DaLoadingLayer& layer : m_scene)
                    prepare(layer, m_layers[layer.id]);
                place();
                // (read again: a layer's first preparation and the first swap chain take time of their own)
                if (IsWindowVisible(m_window) && m_chain)
                    render(da_media_time());
                else
                    std::this_thread::sleep_for(std::chrono::milliseconds(16));
            }
            else if (m_fadeFrom)
            {
                // the sound of a video goes out in a quarter of a second, then the loading's layers go
                const float k = 1.f - std::min(float(now - m_fadeFrom) / 250.f, 1.f);
                for (auto& [id, state] : m_layers)
                    if (state.source)
                        state.source->volume(state.silent ? 0.f : volume() * k);
                if (k <= 0.f)
                {
                    m_fadeFrom = 0;
                    clear_layers();
                    m_scene.clear();
                    m_gpu.idle();
                }
                else
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }

            if (m_gpu.lost)
            {
                Msg("! [loading] the loading screen's own thread stops; the game draws its loading screens itself");
                die();
            }
        }
        da_watchdog_unwatch();
        {
            std::lock_guard guard(lock);
            if (abandoned)
                return;
            closing = true;
        }
        wake.notify_all();
        shutdown();
    }

    friend class Backend;
};

class Backend final : public DaLoadingBackend
{
    // A presenter whose thread was left behind is never freed: the thread may still come back to it.
    Presenter& m_presenter = *new Presenter;
    u32 m_version{};
    bool m_stalled{}; // said once per stall, under the presenter's lock

public:
    ~Backend() override
    {
        if (!m_presenter.abandoned)
            delete &m_presenter;
    }

    bool start(void* gameWindow) override
    {
        m_presenter.game = static_cast<HWND>(gameWindow);
        m_presenter.start();
        return true;
    }

    void stop() override { m_presenter.stop(); }

    void publish(const DaLoadingScene& scene, pcstr captureDir) override
    {
        if (m_presenter.dead.load())
            return;
        {
            std::lock_guard guard(m_presenter.lock);
            m_presenter.scene = scene;
            m_presenter.sceneVersion = ++m_version;
            m_presenter.want = true;
            if (captureDir && !m_presenter.captureDir[0])
                xr_strcpy(m_presenter.captureDir, captureDir);
        }
        m_presenter.wake.notify_all();
    }

    void progress(float progress) override { m_presenter.progress.store(progress, std::memory_order_relaxed); }

    // The game shows its own frames next: the window and its swap chain go first (a frame of the presenter's at most).
    void hide() override
    {
        std::unique_lock guard(m_presenter.lock);
        if (!m_presenter.want)
            return;
        m_presenter.want = false;
        m_presenter.wake.notify_all();
        m_presenter.wake.wait_for(guard, std::chrono::milliseconds(100), [&] { return m_presenter.hiddenAck; });
    }

    bool failed() const override { return m_presenter.dead.load(); }

    // A presenter that has not gone round its loop for a while draws nothing: the game draws its loading screen itself.
    bool shown() override
    {
        std::lock_guard guard(m_presenter.lock);
        if (!m_presenter.want || !m_presenter.ready || !m_presenter.drawing.load(std::memory_order_acquire) ||
            m_presenter.dead.load())
            return false;
        const bool alive = m_presenter.alive();
        if (!alive && !m_stalled)
            Msg("! [loading] the loading screen's own thread has not drawn for %llu s: the game draws its loading screen "
                "itself", Presenter::kAliveMs / 1000);
        m_stalled = !alive;
        return alive;
    }
};
} // namespace
} // namespace gvk::loading

DaLoadingBackend* gvk::MakeLoadingBackend()
{
    return xr_new<gvk::loading::Backend>();
}
