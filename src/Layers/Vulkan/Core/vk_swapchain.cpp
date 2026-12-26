// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Swap chain: gvk::SwapChain over VkSwapchainKHR. GetBuffer(0) is a texture of the layer the frame renders
// into; Present submits the frame first, then acquires an image and copies the back buffer into it. Only that
// copy waits for the display: a semaphore wait covers every command of its submission at its stages, so a
// frame recorded after a lazy acquire stalled whole until vsync freed an image. Three images under vsync
// (two cost a frame of throughput), the present mode switches without a new swap chain where
// VK_EXT_swapchain_maintenance1 allows it, and with present_wait a vsync'd present is queued only after the
// previous one reached the display, or the one before it while frames come slower than the refresh
// (present_pacing.h).
#include "vk_layer.h"

#include <algorithm>
#include <cstring>

namespace gvk::impl
{
namespace
{
constexpr u64 kPresentWaitNs = 100ull * 1000 * 1000;
constexpr u64 kLatencyWaitNs = 100ull * 1000 * 1000;

// What a surface may hold a back buffer in: its own format, else the one with the channels in another order (the copy into
// the image reorders them), and the colours the format stands for (CarriesOutput, vk_api.h).
struct SurfaceOutput
{
    VkFormat formats[2];
    VkColorSpaceKHR colours;
};

SurfaceOutput OutputOf(gvk::Format format)
{
    switch (format)
    {
    case gvk::FORMAT_R8G8B8A8_UNORM:
    case gvk::FORMAT_R8G8B8A8_UNORM_SRGB:
        return {{VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8A8_UNORM}, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    case gvk::FORMAT_R10G10B10A2_UNORM:
        return {{VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_FORMAT_A2R10G10B10_UNORM_PACK32}, VK_COLOR_SPACE_HDR10_ST2084_EXT};
    case gvk::FORMAT_R16G16B16A16_FLOAT:
        return {{VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT}, VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT};
    default: return {{VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM}, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    }
}

// Null where the surface has no such pair.
const VkSurfaceFormatKHR* FindOutput(const std::vector<VkSurfaceFormatKHR>& formats, const SurfaceOutput& output)
{
    for (const VkFormat wanted : output.formats)
    {
        for (const VkSurfaceFormatKHR& f : formats)
        {
            if (f.format == wanted && f.colorSpace == output.colours)
                return &f;
        }
    }
    return nullptr;
}

VkFormat SrgbOf(VkFormat format)
{
    switch (format)
    {
    case VK_FORMAT_R8G8B8A8_UNORM: return VK_FORMAT_R8G8B8A8_SRGB;
    case VK_FORMAT_B8G8R8A8_UNORM: return VK_FORMAT_B8G8R8A8_SRGB;
    default: return VK_FORMAT_UNDEFINED;
    }
}

// The bytes of an sRGB format are those of its UNORM twin: a copy between the two keeps the colours.
VkFormat UnormOf(VkFormat format)
{
    switch (format)
    {
    case VK_FORMAT_R8G8B8A8_SRGB: return VK_FORMAT_R8G8B8A8_UNORM;
    case VK_FORMAT_B8G8R8A8_SRGB: return VK_FORMAT_B8G8R8A8_UNORM;
    default: return format;
    }
}

// The device kept quiet for a swap chain's change. The loading screen's presenter holds it for a submit or a present
// at a time; one that does not let it go is not waited for: the game never stops for its loading screen. The change
// is marked meanwhile, so the presenter does not come back in the middle of it.
class QuietForChange
{
public:
    explicit QuietForChange(Device* dev) : m_dev(dev)
    {
        constexpr u32 kLimitMs = 250;
        ++dev->quietChanging;
        m_quiet = LockPumping(dev->quietLock, kLimitMs);
        if (!m_quiet.owns_lock())
            Log("! the loading screen's presenter has kept the device for %u ms: the swap chain changes without it", kLimitMs);
    }
    ~QuietForChange()
    {
        if (m_quiet.owns_lock())
            m_quiet.unlock();
        --m_dev->quietChanging;
    }
    QuietForChange(const QuietForChange&) = delete;
    QuietForChange& operator=(const QuietForChange&) = delete;

private:
    Device* m_dev;
    std::unique_lock<std::recursive_mutex> m_quiet;
};
} // namespace

gvk::Result SwapChain::Create(Device* device, void* window, const gvk::SwapChainDesc1& desc, SwapChain** out)
{
    *out = nullptr;
    auto* chain = new (std::nothrow) SwapChain();
    if (!chain)
        return gvk::Result::OutOfMemory;
    chain->m_device = device;
    device->AddRef();
    chain->m_window = window;
    chain->m_desc = desc;
    // Only the first buffer is ever rendered into; the rest is the layer's business.
    if (!chain->m_desc.BufferCount)
        chain->m_desc.BufferCount = 2;
    if (!chain->CreateSurface())
    {
        chain->Release();
        return gvk::Result::Failed;
    }
    VkBool32 supported = VK_FALSE;
    g_vk.vkGetPhysicalDeviceSurfaceSupportKHR(device->physical, device->graphicsFamily, chain->m_surface, &supported);
    if (!supported)
    {
        Log("! the graphics queue cannot present to the window");
        chain->Release();
        return gvk::Result::Failed;
    }
    for (VkSemaphore& s : chain->m_acquire)
    {
        VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        if (g_vk.vkCreateSemaphore(device->vk, &info, nullptr, &s) != VK_SUCCESS)
        {
            chain->Release();
            return gvk::Result::Failed;
        }
    }
    gvk::Result made = chain->CreateNative(1);
    if (gvk::Succeeded(made))
        made = chain->CreateBackBuffer();
    if (gvk::Failed(made))
    {
        chain->Release();
        return made;
    }
    *out = chain;
    return gvk::Result::Ok;
}

bool SwapChain::CreateSurface()
{
    const VkResult result = Platform::make_surface(m_device->instance, g_vk.makeSurface, m_window, m_surface);
    if (result != VK_SUCCESS)
        Log("! the window's surface cannot be made: %s", ResultText(result));
    return result == VK_SUCCESS;
}

gvk::Result SwapChain::CreateBackBuffer()
{
    if (m_backBuffer)
    {
        m_backBuffer->Release();
        m_backBuffer = nullptr;
    }
    gvk::Texture2DDesc td{};
    td.Width = m_desc.Width;
    td.Height = m_desc.Height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = m_desc.Format;
    td.SampleDesc.Count = 1;
    td.Usage = gvk::USAGE_DEFAULT;
    td.BindFlags = gvk::BIND_RENDER_TARGET | gvk::BIND_SHADER_RESOURCE;
    if (m_desc.BufferUsage & gvk::USAGE_UNORDERED_ACCESS)
        td.BindFlags |= gvk::BIND_UNORDERED_ACCESS;
    gvk::Texture2D* texture = nullptr;
    const gvk::Result made = m_device->CreateTexture2D(&td, nullptr, &texture);
    if (gvk::Failed(made))
    {
        Log("! the back buffer (%ux%u, format %u) could not be created", m_desc.Width, m_desc.Height, unsigned(m_desc.Format));
        return made;
    }
    m_backBuffer = static_cast<Texture2D*>(texture);
    return gvk::Result::Ok;
}

gvk::Result SwapChain::CreateNative(u32 syncInterval)
{
    Device* dev = m_device;
    dev->submitter.Drain();
    VkSurfaceCapabilitiesKHR caps{};
    VkResult result = g_vk.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(dev->physical, m_surface, &caps);
    if (result != VK_SUCCESS)
        return gvk::Result::Failed;
    // A minimized window has no surface to present to: presents report it occluded until it is back.
    if (caps.currentExtent.width == 0 || caps.currentExtent.height == 0)
    {
        m_minimized = true;
        return gvk::Result::Ok;
    }
    m_minimized = false;

    u32 count = 0;
    g_vk.vkGetPhysicalDeviceSurfaceFormatsKHR(dev->physical, m_surface, &count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(count);
    g_vk.vkGetPhysicalDeviceSurfaceFormatsKHR(dev->physical, m_surface, &count, formats.data());
    const SurfaceOutput output = OutputOf(m_desc.Format);
    const VkSurfaceFormatKHR* found = FindOutput(formats, output);
    m_outputLost.store(!found && output.colours != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, std::memory_order_release);
    if (!found)
        found = FindOutput(formats, OutputOf(gvk::FORMAT_R8G8B8A8_UNORM));
    if (!found && !formats.empty())
        found = &formats[0];
    // The image's own format is what its views use.
    const VkSurfaceFormatKHR chosen = found ? *found : VkSurfaceFormatKHR{VK_FORMAT_UNDEFINED, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    m_vkFormat = chosen.format;

    count = 0;
    g_vk.vkGetPhysicalDeviceSurfacePresentModesKHR(dev->physical, m_surface, &count, nullptr);
    std::vector<VkPresentModeKHR> modes(count);
    g_vk.vkGetPhysicalDeviceSurfacePresentModesKHR(dev->physical, m_surface, &count, modes.data());
    auto has = [&](VkPresentModeKHR m) { return std::find(modes.begin(), modes.end(), m) != modes.end(); };
    // Vsync off: tearing where the panel allows it (what gvk::PRESENT_ALLOW_TEARING asked for), else the
    // newest frame without tearing.
    m_tearingMode = has(VK_PRESENT_MODE_IMMEDIATE_KHR) ? VK_PRESENT_MODE_IMMEDIATE_KHR :
        has(VK_PRESENT_MODE_MAILBOX_KHR) ? VK_PRESENT_MODE_MAILBOX_KHR : VK_PRESENT_MODE_FIFO_KHR;
    m_relaxedSupported = has(VK_PRESENT_MODE_FIFO_RELAXED_KHR);
    m_vsyncMode = m_adaptive && m_relaxedSupported ? VK_PRESENT_MODE_FIFO_RELAXED_KHR : VK_PRESENT_MODE_FIFO_KHR;
    // A provider without vsync has one mode, the newest whole frame: the game's vsync (a loading screen has none)
    // then never makes its chain again.
    if (m_provider && !m_provider->TakesVsync())
        m_vsyncMode = m_tearingMode = has(VK_PRESENT_MODE_MAILBOX_KHR) ? VK_PRESENT_MODE_MAILBOX_KHR : m_tearingMode;
    m_mode = syncInterval ? m_vsyncMode : m_tearingMode;
    m_syncInterval = syncInterval;

    u32 images = (std::max)(3u, caps.minImageCount);
    if (caps.maxImageCount)
        images = (std::min)(images, caps.maxImageCount);

    VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    info.surface = m_surface;
    info.minImageCount = images;
    info.imageFormat = chosen.format;
    info.imageColorSpace = chosen.colorSpace;
    info.imageExtent = caps.currentExtent.width != 0xFFFFFFFFu ? caps.currentExtent : VkExtent2D{m_desc.Width, m_desc.Height};
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    info.imageUsage |= caps.supportedUsageFlags & (VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR :
                                                                                            VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    info.presentMode = m_mode;
    info.clipped = VK_TRUE;
    info.oldSwapchain = m_swapchain;
    VkSwapchainLatencyCreateInfoNV latency{VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV};
    latency.latencyModeEnable = VK_TRUE;
    if (dev->caps.lowLatency)
        info.pNext = &latency;
    // sRGB views of the back buffer need a mutable swap chain.
    VkFormat viewFormats[2] = {chosen.format, SrgbOf(chosen.format)};
    VkImageFormatListCreateInfo formatList{VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO};
    if (dev->mutableSwapchain && viewFormats[1] != VK_FORMAT_UNDEFINED)
    {
        info.flags |= VK_SWAPCHAIN_CREATE_MUTABLE_FORMAT_BIT_KHR;
        formatList.viewFormatCount = 2;
        formatList.pViewFormats = viewFormats;
        formatList.pNext = info.pNext;
        info.pNext = &formatList;
    }
    // Both present modes up front: vsync switches per present without a new swap chain.
    VkPresentModeKHR switchable[2] = {m_vsyncMode, m_tearingMode};
    VkSwapchainPresentModesCreateInfoEXT modesInfo{VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODES_CREATE_INFO_EXT};
    m_switchModes = false;
    if (dev->swapchainMaintenance && m_tearingMode != m_vsyncMode)
    {
        VkSurfacePresentModeEXT surfaceMode{VK_STRUCTURE_TYPE_SURFACE_PRESENT_MODE_EXT};
        surfaceMode.presentMode = m_mode;
        VkPhysicalDeviceSurfaceInfo2KHR surfaceInfo{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SURFACE_INFO_2_KHR, &surfaceMode};
        surfaceInfo.surface = m_surface;
        VkPresentModeKHR compatible[8]{};
        VkSurfacePresentModeCompatibilityEXT compat{VK_STRUCTURE_TYPE_SURFACE_PRESENT_MODE_COMPATIBILITY_EXT};
        compat.presentModeCount = 8;
        compat.pPresentModes = compatible;
        VkSurfaceCapabilities2KHR caps2{VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_2_KHR, &compat};
        if (g_vk.vkGetPhysicalDeviceSurfaceCapabilities2KHR &&
            g_vk.vkGetPhysicalDeviceSurfaceCapabilities2KHR(dev->physical, &surfaceInfo, &caps2) == VK_SUCCESS)
        {
            const VkPresentModeKHR other = m_mode == m_vsyncMode ? m_tearingMode : m_vsyncMode;
            for (u32 i = 0; i < compat.presentModeCount; ++i)
                m_switchModes |= compatible[i] == other;
        }
        if (m_switchModes)
        {
            modesInfo.presentModeCount = 2;
            modesInfo.pPresentModes = switchable;
            modesInfo.pNext = info.pNext;
            info.pNext = &modesInfo;
        }
    }
    VkSwapchainKHR created = VK_NULL_HANDLE;
    if (m_provider)
    {
        // A provider takes the plain description (no per-present modes, no sRGB views) and holds one chain
        // at a time: the old one goes first.
        info.flags &= ~VkSwapchainCreateFlagsKHR(VK_SWAPCHAIN_CREATE_MUTABLE_FORMAT_BIT_KHR);
        info.pNext = nullptr;
        m_switchModes = false;
        DestroyNative();
        info.oldSwapchain = VK_NULL_HANDLE;
        const auto quiet = QuietForChange(dev);
        result = VkResult(m_provider->Create(&info, &created));
    }
    else
    {
        // An SDK's proxy may wait for the whole device (Device::quietLock).
        const auto quiet = QuietForChange(dev);
        result = g_vk.vkCreateSwapchainKHR(dev->vk, &info, nullptr, &created);
        if (result != VK_SUCCESS && (info.flags & VK_SWAPCHAIN_CREATE_MUTABLE_FORMAT_BIT_KHR))
        {
            info.flags &= ~VkSwapchainCreateFlagsKHR(VK_SWAPCHAIN_CREATE_MUTABLE_FORMAT_BIT_KHR);
            modesInfo.pNext = dev->caps.lowLatency ? &latency : nullptr;
            info.pNext = m_switchModes ? &modesInfo : modesInfo.pNext;
            result = g_vk.vkCreateSwapchainKHR(dev->vk, &info, nullptr, &created);
        }
    }
    if (result != VK_SUCCESS || !created)
    {
        Log("! %s failed: %s", m_provider ? "the swap chain provider" : "vkCreateSwapchainKHR", ResultText(result));
        return gvk::Result::Failed;
    }
    // The old chain is retired: its images go with the wrappers.
    DestroyNative();
    m_swapchain = created;
    m_chainProvider = m_provider;
    m_openProvider = nullptr;
    m_chainFirstId = m_presentId + 1;
    m_clock.Reset();
    m_mutable = (info.flags & VK_SWAPCHAIN_CREATE_MUTABLE_FORMAT_BIT_KHR) != 0;
    m_extent = info.imageExtent;

    count = 0;
    std::vector<VkImage> handles;
    if (m_chainProvider)
    {
        m_chainProvider->GetImages(m_swapchain, &count, nullptr);
        handles.resize(count);
        m_chainProvider->GetImages(m_swapchain, &count, handles.data());
    }
    else
    {
        g_vk.vkGetSwapchainImagesKHR(dev->vk, m_swapchain, &count, nullptr);
        handles.resize(count);
        g_vk.vkGetSwapchainImagesKHR(dev->vk, m_swapchain, &count, handles.data());
    }
    gvk::Texture2DDesc td{};
    td.Width = m_extent.width;
    td.Height = m_extent.height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = m_desc.Format;
    td.SampleDesc.Count = 1;
    td.Usage = gvk::USAGE_DEFAULT;
    td.BindFlags = gvk::BIND_RENDER_TARGET | gvk::BIND_SHADER_RESOURCE;
    for (VkImage image : handles)
    {
        Texture2D* t = Texture2D::CreateForSwapChain(dev, image, td);
        if (!t)
            return gvk::Result::OutOfMemory;
        // Views use the image's real format (a BGRA chain behind an RGBA description is fine).
        t->imageInfo.format = chosen.format;
        t->imageInfo.flags = m_mutable ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT : 0;
        t->imageInfo.usage = info.imageUsage;
        m_buffers.push_back(t);
        VkSemaphore done = VK_NULL_HANDLE;
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        g_vk.vkCreateSemaphore(dev->vk, &si, nullptr, &done);
        m_renderDone.push_back(done);
    }
    m_acquired = false;
    m_outOfDate = false;
    if (dev->caps.lowLatency && !m_chainProvider)
    {
        std::lock_guard lock(m_latencyLock);
        m_latencyChain = m_swapchain;
    }
    m_generation.fetch_add(1, std::memory_order_release);
    Log("* swap chain: %ux%u, %u images, %s, %s, %s", m_extent.width, m_extent.height, count,
        chosen.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT ? "HDR10" :
        chosen.colorSpace == VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT ? "scRGB" : "sRGB",
        m_mode == VK_PRESENT_MODE_FIFO_KHR ? "vsync" : m_mode == VK_PRESENT_MODE_FIFO_RELAXED_KHR ? "adaptive vsync" :
        m_mode == VK_PRESENT_MODE_IMMEDIATE_KHR ? "tearing" : "mailbox",
        m_switchModes ? "mode switches in place" : "mode switches recreate it");
    return gvk::Result::Ok;
}

void SwapChain::DestroyNative(bool last)
{
    Device* dev = m_device;
    // A present still written ahead uses the chain.
    if (CommandStream* stream = dev->Ahead())
        stream->Sync();
    dev->submitter.Drain();
    if (m_swapchain || !m_buffers.empty())
    {
        // Every frame that used the images has to finish first (present included).
        dev->WaitIdle();
    }
    for (Texture2D* t : m_buffers)
        t->Release();
    m_buffers.clear();
    {
        std::lock_guard lock(m_latencyLock);
        m_latencyChain = VK_NULL_HANDLE;
    }
    if (m_swapchain)
    {
        const auto quiet = QuietForChange(dev);
        if (m_chainProvider)
        {
            m_chainProvider->Destroy(m_swapchain, last);
            m_openProvider = last ? nullptr : m_chainProvider;
        }
        else
            g_vk.vkDestroySwapchainKHR(dev->vk, m_swapchain, nullptr);
    }
    else if (last && m_openProvider)
    {
        // Its chain went earlier, for one that was not made.
        const auto quiet = QuietForChange(dev);
        std::exchange(m_openProvider, nullptr)->Destroy(nullptr, true);
    }
    // After the chain: until then a present may still wait for them.
    for (VkSemaphore s : m_renderDone)
    {
        if (s)
            g_vk.vkDestroySemaphore(dev->vk, s, nullptr);
    }
    m_renderDone.clear();
    m_swapchain = VK_NULL_HANDLE;
    m_chainProvider = nullptr;
    m_acquired = false;
    m_pendingAcquire = VK_NULL_HANDLE;
}

bool SwapChain::Acquire()
{
    if (m_acquired)
        return true;
    AwaitPresent();
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        if (m_outOfDate || !m_swapchain)
        {
            // Not on the recording thread: making the chain may send the window messages, which the window's
            // thread, waiting for this one, would never answer. The writer makes it at its next Present; this
            // frame is not shown.
            if (const CommandStream* stream = m_device->stream; stream && stream->OnRecordingThread())
                return false;
            if (gvk::Failed(CreateNative(m_syncInterval)) || m_minimized || !m_swapchain)
                return false;
        }
        const VkSemaphore semaphore = m_acquire[m_acquireIndex];
        u32 index = 0;
        const HoldUp wait;
        const VkResult result = m_chainProvider ?
            VkResult(m_chainProvider->Acquire(m_swapchain, UINT64_MAX, semaphore, &index)) :
            g_vk.vkAcquireNextImageKHR(m_device->vk, m_swapchain, UINT64_MAX, semaphore, VK_NULL_HANDLE, &index);
        if (result == VK_ERROR_OUT_OF_DATE_KHR)
        {
            m_outOfDate = true;
            continue;
        }
        if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
        {
            m_device->ReportLost(result);
            return false;
        }
        if (result == VK_SUBOPTIMAL_KHR)
            m_outOfDate = true; // after this frame's present
        m_current = index;
        m_acquireIndex = (m_acquireIndex + 1) % u32(std::size(m_acquire));
        m_pendingAcquire = semaphore;
        m_acquired = true;
        // The image's old contents are gone (flip discard): the copy transitions it from UNDEFINED after the
        // stage the acquire is waited at.
        Texture2D* t = m_buffers[index];
        t->states.assign(1, ImageState{VK_IMAGE_LAYOUT_UNDEFINED, kAcquireStages, VK_ACCESS_2_NONE, VK_PIPELINE_STAGE_2_NONE,
            VK_ACCESS_2_NONE});
        t->uniform = true;
        return true;
    }
    return false;
}


// ---- gvk::Object ---------------------------------------------------------------------------------------

u32 SwapChain::AddRef()
{
    return m_refs.fetch_add(1, std::memory_order_relaxed) + 1;
}

u32 SwapChain::Release()
{
    const u32 refs = m_refs.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (refs)
        return refs;
    Device* dev = m_device;
    if (dev)
    {
        DestroyNative(true);
        if (m_backBuffer)
            m_backBuffer->Release();
        for (VkSemaphore s : m_acquire)
        {
            if (s)
                g_vk.vkDestroySemaphore(dev->vk, s, nullptr);
        }
        if (m_latencyWake)
            g_vk.vkDestroySemaphore(dev->vk, m_latencyWake, nullptr);
        if (m_surface)
            g_vk.vkDestroySurfaceKHR(dev->instance, m_surface, nullptr);
    }
    if (dev)
        dev->Release();
    delete this;
    return 0;
}

// ---- presentation -------------------------------------------------------------------------------

gvk::Result SwapChain::Present(u32 syncInterval, u32 flags)
{
    Device* dev = m_device;
    if (dev->lost)
        return gvk::Result::DeviceLost;
    if (flags & gvk::PRESENT_TEST)
        return Platform::window_minimized(m_window) ? gvk::Result::Occluded : gvk::Result::Ok;
    CommandStream* stream = dev->Ahead();
    if (!stream)
        return PresentNow(syncInterval, flags);
    // A chain to make again is made here, on the window's thread, once the recording thread caught up.
    if (m_outOfDate.load(std::memory_order_acquire) || !m_swapchain)
    {
        stream->Sync();
        CreateNative(m_syncInterval);
    }
    // The frame ends on the recording thread; the writer goes on with the next one, at most one frame ahead.
    stream->Run([this, syncInterval, flags](Context&) {
        m_lastResult.store(PresentNow(syncInterval, flags), std::memory_order_release);
        m_device->stream->NoteFrameDone();
    });
    stream->Flush();
    stream->FrameHandedOver();
    return dev->lost ? gvk::Result::DeviceLost : m_lastResult.load(std::memory_order_acquire);
}

gvk::Result SwapChain::PresentNow(u32 syncInterval, u32 flags)
{
    Device* dev = m_device;
    if (dev->lost)
        return gvk::Result::DeviceLost;
    // A chain provider owns the queue order and may present from its own thread: nothing moves then.
    const bool allowThread = dev->submitWanted.load(std::memory_order_relaxed) && !m_provider && !m_chainProvider;
    if (allowThread != dev->submitter.Running())
        dev->SetSubmitThread(allowThread);
    Context* imm = dev->immediate;
    NoteVideoMemory(dev);
    syncInterval = (std::min)(syncInterval, 1u);
    if (syncInterval != m_syncInterval)
    {
        m_syncInterval = syncInterval;
        // Without mode switching in place a new chain carries the new mode.
        if (!m_switchModes && m_vsyncMode != m_tearingMode)
            m_outOfDate = true;
    }
    // The frame goes to the GPU first and waits for nothing of the display.
    const u64 frameValue = imm->Submit();
    if (dev->stream && dev->stream->OnRecordingThread())
        dev->stream->NoteFrameSubmitted();
    if (!Acquire())
    {
        // Minimized: the frame's work ran and its memory is recycled.
        dev->EndFrame(frameValue);
        return m_minimized ? gvk::Result::Occluded : gvk::Result::Ok;
    }
    Texture2D* image = m_buffers[m_current];
    Texture2D* source = m_backBuffer;
    if (source && imm->Cmd())
    {
        imm->RequireImageAll(source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
            VK_ACCESS_2_TRANSFER_READ_BIT);
        imm->RequireImageAll(image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
            VK_ACCESS_2_TRANSFER_WRITE_BIT);
        imm->FlushBarriers();
        const VkImageSubresourceLayers layers{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        const bool sameSize = source->width == m_extent.width && source->height == m_extent.height;
        if (sameSize && UnormOf(source->imageInfo.format) == UnormOf(image->imageInfo.format))
        {
            const VkImageCopy region{layers, {}, layers, {}, {m_extent.width, m_extent.height, 1}};
            g_vk.vkCmdCopyImage(imm->Cmd(), source->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image->image,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        }
        else
        {
            // Another channel order, or a window resized ahead of ResizeBuffers: a stretch.
            VkImageBlit blit{};
            blit.srcSubresource = blit.dstSubresource = layers;
            blit.srcOffsets[1] = {int32_t(source->width), int32_t(source->height), 1};
            blit.dstOffsets[1] = {int32_t(m_extent.width), int32_t(m_extent.height), 1};
            g_vk.vkCmdBlitImage(imm->Cmd(), source->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image->image,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, sameSize ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
        }
        const VkImageLayout handover = m_chainProvider && m_chainProvider->ReadsPresentedImage() ?
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        imm->RequireImageAll(image, handover, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE);
        imm->FlushBarriers();
    }
    const VkSemaphore done = m_renderDone[m_current];
    const VkSemaphore acquired = m_pendingAcquire;
    m_pendingAcquire = VK_NULL_HANDLE;
    const u64 value = imm->Submit(acquired, done);

    // One present per refresh with vsync: the previous present has to reach the display first, or the one
    // before it while frames come slower than the refresh (present_pacing.h).
    m_clock.Tick(std::chrono::steady_clock::now(), m_refreshRate.load(std::memory_order_relaxed));
    const u64 queued = m_clock.Slower() && !dev->createInfo.strictVsync ? 1 : 0;
    // A provider's chain is no driver chain: it paces its own presents.
    if (dev->caps.presentWait && m_syncInterval && !m_chainProvider && m_presentId > queued &&
        m_presentId - queued >= m_chainFirstId)
        g_vk.vkWaitForPresentKHR(dev->vk, m_swapchain, m_presentId - queued, kPresentWaitNs);

    // An SDK's frame id when it named one (present ids only grow).
    const u64 id = (std::max)(m_presentId + 1, m_requestedPresentId);
    m_requestedPresentId = 0;
    const VkPresentModeKHR mode = m_syncInterval ? m_vsyncMode : m_tearingMode;
    SubmitJob& job = dev->submitJob;
    job.Clear();
    job.present = this;
    job.done = done;
    job.swapchain = m_swapchain;
    job.image = m_current;
    job.presentId = id;
    job.usePresentId = dev->caps.presentWait && !m_chainProvider;
    job.mode = mode;
    job.useMode = m_switchModes;
    job.marker = std::exchange(m_marker, nullptr);
    job.markerToken = m_markerToken;
    if (dev->submitter.Running())
    {
        m_presentPending.store(true, std::memory_order_release);
        dev->submitter.Push(job);
    }
    else
        PresentFromThread(job);
    m_presentId = id;
    m_mode = mode;
    m_acquired = false;
    ++m_presentCount;
    dev->EndFrame(value);
    return dev->lost ? gvk::Result::DeviceLost : gvk::Result::Ok;
}

void SwapChain::PresentFromThread(const SubmitJob& job)
{
    Device* dev = m_device;
    VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &job.done;
    info.swapchainCount = 1;
    info.pSwapchains = &job.swapchain;
    info.pImageIndices = &job.image;
    VkPresentIdKHR presentId{VK_STRUCTURE_TYPE_PRESENT_ID_KHR};
    if (job.usePresentId)
    {
        presentId.swapchainCount = 1;
        presentId.pPresentIds = &job.presentId;
        info.pNext = &presentId;
    }
    VkSwapchainPresentModeInfoEXT modeInfo{VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODE_INFO_EXT};
    if (job.useMode)
    {
        modeInfo.swapchainCount = 1;
        modeInfo.pPresentModes = &job.mode;
        modeInfo.pNext = info.pNext;
        info.pNext = &modeInfo;
    }
    if (job.marker)
        job.marker(job.markerToken, false);
    VkResult result;
    {
        const HoldUp wait;
        std::unique_lock lock(dev->graphicsQueueLock, std::defer_lock);
        if (!m_chainProvider || m_chainProvider->PresentsUnderQueueLock())
            lock.lock();
        result = m_chainProvider ? VkResult(m_chainProvider->Present(dev->graphicsQueue, &info)) :
                                   g_vk.vkQueuePresentKHR(dev->graphicsQueue, &info);
    }
    if (job.marker)
        job.marker(job.markerToken, true);
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
        m_outOfDate = true;
    else if (result == VK_ERROR_DEVICE_LOST)
        dev->ReportLost(result);
    m_presentPending.store(false, std::memory_order_release);
}

gvk::Result SwapChain::GetBuffer(u32 buffer, gvk::Texture2D** surface)
{
    if (!surface)
        return gvk::Result::InvalidArgument;
    *surface = nullptr;
    if (buffer != 0)
    {
        static constexpr char kFormat[] = "~ GetBuffer(%u): only the current back buffer (0) exists for the engine";
        LogOnce(kFormat, kFormat, buffer);
    }
    if (!m_backBuffer)
        return gvk::Result::Failed;
    m_backBuffer->AddRef();
    *surface = m_backBuffer;
    return gvk::Result::Ok;
}

gvk::Result SwapChain::GetDesc(gvk::SwapChainDesc* desc)
{
    if (!desc)
        return gvk::Result::InvalidArgument;
    *desc = {};
    desc->BufferDesc.Width = m_desc.Width;
    desc->BufferDesc.Height = m_desc.Height;
    desc->BufferDesc.Format = m_desc.Format;
    desc->SampleDesc = m_desc.SampleDesc;
    desc->BufferUsage = m_desc.BufferUsage;
    desc->BufferCount = m_desc.BufferCount;
    desc->OutputWindow = m_window;
    desc->Windowed = TRUE;
    desc->SwapEffect = gvk::SWAP_EFFECT_FLIP_DISCARD;
    desc->Flags = m_desc.Flags;
    return gvk::Result::Ok;
}

gvk::Result SwapChain::GetDesc1(gvk::SwapChainDesc1* desc)
{
    if (!desc)
        return gvk::Result::InvalidArgument;
    *desc = m_desc;
    desc->SwapEffect = gvk::SWAP_EFFECT_FLIP_DISCARD;
    return gvk::Result::Ok;
}

gvk::Result SwapChain::ResizeBuffers(u32 count, u32 width, u32 height, gvk::Format format, u32 flags)
{
    if (CommandStream* stream = m_device->Ahead())
        stream->Sync();
    const Platform::WindowSize client = Platform::window_size(m_window);
    gvk::SwapChainDesc1 asked = m_desc;
    asked.Width = width ? width : client.width;
    asked.Height = height ? height : client.height;
    if (format != gvk::FORMAT_UNKNOWN)
        asked.Format = format;
    if (count)
        asked.BufferCount = count;
    asked.Flags = flags;
    // A chain that is what was asked for stays.
    if (m_swapchain && m_backBuffer && !m_outOfDate && asked.Width == m_desc.Width && asked.Height == m_desc.Height &&
        asked.Format == m_desc.Format && asked.BufferCount == m_desc.BufferCount && asked.Flags == m_desc.Flags)
        return gvk::Result::Ok;
    m_desc = asked;
    // The chain there is goes once the next one is made with it (oldSwapchain): beside none the driver takes a fifth of a
    // second. A minimized window keeps it, and a present makes the next one.
    m_outOfDate = true;
    m_outputLost = false; // a minimized window makes no chain that would tell
    const gvk::Result made = CreateNative(m_syncInterval);
    if (gvk::Failed(made))
        return made;
    // The engine released its references to the old back buffer (the rule of ResizeBuffers).
    return CreateBackBuffer();
}

gvk::Result SwapChain::ResizeTarget(const gvk::ModeDesc* params)
{
    if (!params)
        return gvk::Result::InvalidArgument;
    // The client area takes the size.
    if (params->Width && params->Height)
        Platform::resize_window(m_window, {params->Width, params->Height});
    return gvk::Result::Ok;
}

// ================================================================================================
// Public API
// ================================================================================================

namespace
{
// The chain behind an gvk::SwapChain of this library; null for another one.
SwapChain* LayerChain(gvk::SwapChain* chain)
{
    if (!chain)
        return nullptr;
    SwapChain* own = static_cast<SwapChain*>(chain);
    return IsLayerDevice(own->Owner()) ? own : nullptr;
}
} // namespace

void WaitForEveryQueue(gvk::Device* device)
{
    if (!IsLayerDevice(device))
        return;
    Device* dev = Device::From(device);
    const auto quiet = QuietForChange(dev);
    const std::scoped_lock locks(dev->graphicsQueueLock, dev->computeQueueLock, dev->transferQueueLock);
    g_vk.vkDeviceWaitIdle(dev->vk);
}

bool SetSwapChainProvider(gvk::SwapChain* chain, SwapChainProvider* provider)
{
    SwapChain* s = LayerChain(chain);
    if (!s || s->m_device->lost)
        return false;
    if (CommandStream* stream = s->m_device->Ahead())
        stream->Sync();
    if (s->m_provider == provider && (s->m_swapchain || s->m_minimized))
        return true;
    const auto takes = [](const SwapChainProvider* maker) { return !maker || maker->TakesOldChain(); };
    // A present may still wait for them until its chain is gone.
    const std::vector<VkSemaphore> waited = std::exchange(s->m_renderDone, {});
    bool made = false;
    {
        const ChainHandover handover(takes(s->m_provider) && takes(provider));
        s->DestroyNative(true);
        s->m_provider = provider;
        made = gvk::Succeeded(s->CreateNative(s->m_syncInterval)) && (s->m_swapchain || s->m_minimized);
    }
    for (VkSemaphore one : waited)
    {
        if (one)
            g_vk.vkDestroySemaphore(s->m_device->vk, one, nullptr);
    }
    if (made)
        return true;
    // The layer's own chain again.
    s->m_provider = nullptr;
    s->CreateNative(s->m_syncInterval);
    return false;
}

void EndSwapChain(gvk::SwapChain* chain)
{
    SwapChain* s = LayerChain(chain);
    if (!s || s->m_device->lost)
        return;
    s->DestroyNative(true);
    s->m_provider = nullptr;
}

void AdoptSdk(gvk::SwapChain* chain, void (*handOver)(), void* (*deviceProc)(const char* name))
{
    SwapChain* s = LayerChain(chain);
    if (!s || s->m_device->lost)
        return;
    Device* dev = s->m_device;
    s->DestroyNative(true);
    g_vk.vkDestroySurfaceKHR(dev->instance, std::exchange(s->m_surface, VK_NULL_HANDLE), nullptr);
    {
        // It may submit to the layer's queues itself, or wait for the device.
        const auto quiet = QuietForChange(dev);
        handOver();
        TakeDeviceCalls(deviceProc);
    }
    if (s->CreateSurface())
        s->CreateNative(s->m_syncInterval);
}

void SetNextPresentId(gvk::SwapChain* chain, u64 id)
{
    SwapChain* s = LayerChain(chain);
    if (!s)
        return;
    // The present it names runs on the recording thread: the id goes there in order.
    if (CommandStream* stream = s->m_device->Ahead())
        stream->Run([s, id](Context&) { s->m_requestedPresentId = id; });
    else
        s->m_requestedPresentId = id;
}

void SetPresentMarker(gvk::SwapChain* chain, PresentMarker marker, void* token)
{
    SwapChain* s = LayerChain(chain);
    if (!s)
        return;
    if (CommandStream* stream = s->m_device->Ahead())
    {
        stream->Run([s, marker, token](Context&) {
            s->m_marker = marker;
            s->m_markerToken = token;
        });
        return;
    }
    s->m_marker = marker;
    s->m_markerToken = token;
}

void SetRefreshRate(gvk::SwapChain* chain, float hertz)
{
    if (SwapChain* s = LayerChain(chain))
        s->m_refreshRate.store(hertz, std::memory_order_relaxed);
}

bool CarriesOutput(gvk::SwapChain* chain)
{
    const SwapChain* s = LayerChain(chain);
    return !s || !s->m_outputLost.load(std::memory_order_acquire);
}

u32 SwapChainGeneration(gvk::SwapChain* chain)
{
    SwapChain* s = LayerChain(chain);
    return s ? s->m_generation.load(std::memory_order_acquire) : 0;
}

void AntiLagUpdate(gvk::Device* device, AntiLagStage stage, u64 frame)
{
    if (!IsLayerDevice(device))
        return;
    Device* dev = Device::From(device);
    if (!dev->caps.antiLag || dev->lost)
        return;
    VkAntiLagPresentationInfoAMD info{VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD};
    info.stage = stage == AntiLagStage::Present ? VK_ANTI_LAG_STAGE_PRESENT_AMD : VK_ANTI_LAG_STAGE_INPUT_AMD;
    info.frameIndex = frame;
    // No frame limit here: the engine's limiter holds the player's.
    VkAntiLagDataAMD data{VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD};
    data.mode = stage == AntiLagStage::Released ? VK_ANTI_LAG_MODE_DRIVER_CONTROL_AMD : VK_ANTI_LAG_MODE_ON_AMD;
    data.pPresentationInfo = stage == AntiLagStage::Released ? nullptr : &info;
    g_vk.vkAntiLagUpdateAMD(dev->vk, &data);
}

void SetLatencyMode(gvk::SwapChain* chain, bool on, bool boost)
{
    SwapChain* s = LayerChain(chain);
    if (!s || s->m_device->lost)
        return;
    std::lock_guard lock(s->m_latencyLock);
    if (!s->m_latencyChain)
        return;
    VkLatencySleepModeInfoNV mode{VK_STRUCTURE_TYPE_LATENCY_SLEEP_MODE_INFO_NV};
    mode.lowLatencyMode = on;
    mode.lowLatencyBoost = on && boost;
    // No frame limit here: the engine's limiter holds the player's.
    const VkResult result = g_vk.vkSetLatencySleepModeNV(s->m_device->vk, s->m_latencyChain, &mode);
    if (result != VK_SUCCESS)
        Log("! vkSetLatencySleepModeNV failed: %s", ResultText(result));
}

void LatencySleep(gvk::SwapChain* chain)
{
    SwapChain* s = LayerChain(chain);
    if (!s || s->m_device->lost)
        return;
    const VkDevice vk = s->m_device->vk;
    u64 value = 0;
    {
        std::lock_guard lock(s->m_latencyLock);
        if (!s->m_latencyChain)
            return;
        if (!s->m_latencyWake)
        {
            constexpr VkSemaphoreTypeCreateInfo type{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, nullptr, VK_SEMAPHORE_TYPE_TIMELINE};
            const VkSemaphoreCreateInfo create{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &type};
            if (g_vk.vkCreateSemaphore(vk, &create, nullptr, &s->m_latencyWake) != VK_SUCCESS)
                return;
        }
        value = ++s->m_latencySleeps;
        const VkLatencySleepInfoNV sleep{VK_STRUCTURE_TYPE_LATENCY_SLEEP_INFO_NV, nullptr, s->m_latencyWake, value};
        if (g_vk.vkLatencySleepNV(vk, s->m_latencyChain, &sleep) != VK_SUCCESS)
            return;
    }
    // A chain replaced meanwhile may leave the wake unsaid.
    const VkSemaphoreWaitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, nullptr, 0, 1, &s->m_latencyWake, &value};
    g_vk.vkWaitSemaphores(vk, &wait, kLatencyWaitNs);
}

void MarkLatency(gvk::SwapChain* chain, LatencyMarker marker, u64 frame)
{
    static_assert(u32(LatencyMarker::SimulationStart) == VK_LATENCY_MARKER_SIMULATION_START_NV &&
        u32(LatencyMarker::PresentEnd) == VK_LATENCY_MARKER_PRESENT_END_NV);
    SwapChain* s = LayerChain(chain);
    if (!s || s->m_device->lost)
        return;
    std::lock_guard lock(s->m_latencyLock);
    if (!s->m_latencyChain)
        return;
    const VkSetLatencyMarkerInfoNV info{VK_STRUCTURE_TYPE_SET_LATENCY_MARKER_INFO_NV, nullptr, frame, VkLatencyMarkerNV(marker)};
    g_vk.vkSetLatencyMarkerNV(s->m_device->vk, s->m_latencyChain, &info);
}

void SetSubmitThread(gvk::Device* device, bool enabled)
{
    if (IsLayerDevice(device))
        Device::From(device)->submitWanted.store(enabled, std::memory_order_relaxed);
}

bool SetAdaptiveVsync(gvk::SwapChain* chain, bool adaptive)
{
    SwapChain* s = LayerChain(chain);
    if (!s)
        return false;
    auto apply = [s, adaptive] {
        if (s->m_adaptive != adaptive)
        {
            s->m_adaptive = adaptive;
            // FIFO_RELAXED switches with no other mode in place.
            if (s->m_relaxedSupported)
                s->m_outOfDate = true;
        }
    };
    if (CommandStream* stream = s->m_device->Ahead())
        stream->Run([apply](Context&) { apply(); });
    else
        apply();
    return s->m_relaxedSupported;
}

gvk::Result CreateSwapChainForWindow(gvk::Device* device, void* window, const gvk::SwapChainDesc1* desc,
    gvk::SwapChain** swapChain)
{
    if (swapChain)
        *swapChain = nullptr;
    if (!device || !window || !desc || !swapChain || !IsLayerDevice(device))
        return gvk::Result::InvalidArgument;
    SwapChain* chain = nullptr;
    const gvk::Result made = SwapChain::Create(Device::From(device), window, *desc, &chain);
    if (gvk::Failed(made))
        return made;
    *swapChain = chain;
    return gvk::Result::Ok;
}
} // namespace gvk::impl
