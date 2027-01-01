// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How the frames of a swap chain go out: their pace, their marks and numbers, and the chain an SDK makes in the place of the
// layer's own (AMD FSR and NVIDIA DLSS frame generation).
#pragma once

#include "gvk.h"

namespace gvk::impl
{
// Takes the place of the VkSwapchainKHR calls (handles and structures as pointers). The layer keeps the surface,
// the back buffer and the copy into the acquired image; the provider creates the chain, lists its images,
// acquires and presents. Only one chain of a provider exists at a time: the old one goes before the new one is
// made. Present is called without the layer's queue lock (SubmitToQueue takes it), unless the provider asks for it.
class SwapChainProvider
{
public:
    virtual ~SwapChainProvider() = default;
    // vkCreateSwapchainKHR: `createInfo` a VkSwapchainCreateInfoKHR without extensions, `swapchain` a
    // VkSwapchainKHR* to fill. Returns a VkResult.
    virtual int Create(const void* createInfo, void* swapchain) = 0;
    // `last`: no chain is made through this provider after it (another provider, the layer's own, the end). Null for a
    // provider whose chain went before that was known. What the provider does with the presented frames on queues of
    // its own is over when it returns: the semaphores of the presents go next.
    virtual void Destroy(void* swapchain, bool last) = 0;
    virtual int GetImages(void* swapchain, u32* count, void* images) = 0;
    virtual int Acquire(void* swapchain, u64 timeout, void* semaphore, u32* index) = 0;
    virtual int Present(void* queue, const void* presentInfo) = 0;
    // The provider's own passes read the presented image: it is handed over in SHADER_READ_ONLY_OPTIMAL instead of
    // PRESENT_SRC_KHR.
    virtual bool ReadsPresentedImage() const { return false; }
    // The provider submits to the presenting queue inside Present, on the calling thread: Present is called under the
    // layer's queue lock, and nothing it waits for may need that lock.
    virtual bool PresentsUnderQueueLock() const { return false; }
    // False: the provider paces its own presents and takes no vsync mode. A vsync'd chain is then made with the mode
    // that shows the newest frame without tearing.
    virtual bool TakesVsync() const { return true; }
    // The provider makes and destroys the window's chain through SwapChainGateFunction, a plain one: the chain of the maker
    // before is handed to the driver with it.
    virtual bool TakesOldChain() const { return false; }
};

// Makes the chain again, now, through `provider` (null: the layer's own). No buffer of the chain may be held.
// False for a chain that is not this library's or a chain that could not be made (it is then the layer's own).
bool SetSwapChainProvider(gvk::SwapChain* chain, SwapChainProvider* provider);

// Takes the chain down for good, through its provider while that is still there. Only its last Release may follow.
void EndSwapChain(gvk::SwapChain* chain);

// Adaptive vsync (rs_vsync): the vsync'd presents of a swap chain of this library go out FIFO_RELAXED, which
// tears a frame that missed its refresh; a change recreates the chain at the next present. False when the
// surface has no such mode (or the chain is not this library's): the caller tears late frames itself.
bool SetAdaptiveVsync(gvk::SwapChain* chain, bool adaptive);

// The id the next present of a swap chain of this library carries (VkPresentIdKHR), when it is above the last one:
// an SDK that pairs its latency markers with the presents (Streamline's Reflex on VK_NV_low_latency2) names the frame.
void SetNextPresentId(gvk::SwapChain* chain, u64 id);

// Called around the next real present of `chain` on the thread that performs it: `end` false, then true.
using PresentMarker = void (*)(void* token, bool end);
void SetPresentMarker(gvk::SwapChain* chain, PresentMarker marker, void* token);

// The refresh rate of the display that shows the chain, in hertz, 0 when nobody knows it: what the vsync'd presents are
// paced by (present_pacing.h). Told whenever the window's display or its mode changes.
void SetRefreshRate(gvk::SwapChain* chain, float hertz);

// The colours of a chain follow the format of its back buffer: R10G10B10A2_UNORM is HDR10 (BT.2020, the PQ curve),
// R16G16B16A16_FLOAT is scRGB (linear BT.709, 1.0 = 80 nits), any other is sRGB. False once the last driver chain could
// not be made for them, the display having left its HDR mode: it shows sRGB then, and the caller resizes the buffers to a
// format of 8 bits.
bool CarriesOutput(gvk::SwapChain* chain);

// How many driver chains were made behind `chain`: a setting the driver keeps per chain is given again when it moved.
u32 SwapChainGeneration(gvk::SwapChain* chain);

// AMD Anti-Lag (VK_AMD_anti_lag, NativeCaps::antiLag). Input: right before the input of `frame` is read, the driver
// holds the caller there until the graphics card is about to run out of work. Present: right before that frame's real
// present, on the thread that performs it. Released: the driver's own setting decides again.
enum class AntiLagStage : u32
{
    Input,
    Present,
    Released,
};
void AntiLagUpdate(gvk::Device* device, AntiLagStage stage, u64 frame);

// NVIDIA Reflex without an SDK (VK_NV_low_latency2, NativeCaps::lowLatency). The mode belongs to the driver's chain and is
// given again when SwapChainGeneration moved; on a provider's chain nothing happens. A frame is named by the id its present
// carries (SetNextPresentId). LatencySleep holds the caller, right before the input of a frame is read, until the graphics
// card is about to run out of work; with the mode off it returns at once.
enum class LatencyMarker : u32
{
    SimulationStart,
    SimulationEnd,
    RenderSubmitStart,
    RenderSubmitEnd,
    PresentStart,
    PresentEnd,
};
void SetLatencyMode(gvk::SwapChain* chain, bool on, bool boost);
void LatencySleep(gvk::SwapChain* chain);
void MarkLatency(gvk::SwapChain* chain, LatencyMarker marker, u64 frame);

// How much longer than the thread that presents, which drew it for `drawn`, the recording thread would have been at the frame
// before the last one presented, up to the frame's last submission, had the present before it not kept it. In nanoseconds,
// for the thread that presents.
u64 FrameTail(gvk::Device* device, u64 drawn);
} // namespace gvk::impl

namespace gvk
{
using impl::SwapChainProvider;
using impl::SetSwapChainProvider;
using impl::EndSwapChain;
using impl::SetAdaptiveVsync;
using impl::SetNextPresentId;
using impl::PresentMarker;
using impl::SetPresentMarker;
using impl::SetRefreshRate;
using impl::CarriesOutput;
using impl::SwapChainGeneration;
using impl::AntiLagStage;
using impl::AntiLagUpdate;
using impl::LatencyMarker;
using impl::SetLatencyMode;
using impl::LatencySleep;
using impl::MarkLatency;
using impl::FrameTail;
} // namespace gvk
