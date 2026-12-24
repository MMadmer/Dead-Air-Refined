// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A card that is lost or hangs, as the log tells it: the engine's scopes the card began and did not finish, what the
// driver says of the fault (VK_EXT_device_fault) and which buffer stands, or stood, at the address the driver names.
#include "vk_layer.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>

namespace gvk::impl
{
namespace
{
constexpr u32 kToldScopes = 32;
constexpr u32 kToldFaults = 16;

const char* WhatOf(VkDeviceFaultAddressTypeEXT type)
{
    switch (type)
    {
    case VK_DEVICE_FAULT_ADDRESS_TYPE_READ_INVALID_EXT: return "an invalid read";
    case VK_DEVICE_FAULT_ADDRESS_TYPE_WRITE_INVALID_EXT: return "an invalid write";
    case VK_DEVICE_FAULT_ADDRESS_TYPE_EXECUTE_INVALID_EXT: return "an invalid execution";
    case VK_DEVICE_FAULT_ADDRESS_TYPE_INSTRUCTION_POINTER_UNKNOWN_EXT: return "an instruction that ran then";
    case VK_DEVICE_FAULT_ADDRESS_TYPE_INSTRUCTION_POINTER_INVALID_EXT: return "an invalid instruction";
    case VK_DEVICE_FAULT_ADDRESS_TYPE_INSTRUCTION_POINTER_FAULT_EXT: return "the instruction of the fault";
    default: return nullptr;
    }
}

bool IsData(VkDeviceFaultAddressTypeEXT type)
{
    return type == VK_DEVICE_FAULT_ADDRESS_TYPE_READ_INVALID_EXT || type == VK_DEVICE_FAULT_ADDRESS_TYPE_WRITE_INVALID_EXT;
}

void TellQueue(VkDevice device, const char* what, Timeline& line)
{
    const u64 given = line.NextValue() - 1, done = line.Completed(device);
    if (!given)
        return;
    if (done <= given)
        Log("! %s: %llu of %llu submissions finished", what, static_cast<unsigned long long>(done),
            static_cast<unsigned long long>(given));
    else // a driver may let go of whoever waits by raising the counter past everything given
        Log("! %s: %llu submissions given, the driver gave their counter up", what, static_cast<unsigned long long>(given));
}
} // namespace

gvk::Result Device::GetDeviceRemovedReason()
{
    return lost ? gvk::Result::DeviceLost : gvk::Result::Ok;
}

void Device::ReportLost(VkResult result)
{
    if (result == VK_SUCCESS)
        return;
    if (result != VK_ERROR_DEVICE_LOST)
    {
        LogOnce(reinterpret_cast<const void*>(uintptr_t(0x1000 + int(result))), "! a Vulkan call failed: %s", ResultText(result));
        return;
    }
    // The engine ends the game once `lost` is set: the account is in the log by then, whichever thread met the loss first.
    std::call_once(m_lossTold, [this] {
        Log("! the Vulkan device was lost (GPU hang or driver reset)");
        TellScopes();
        TellFault();
    });
    lost = true;
}

bool Device::WaitFor(Timeline& line, u64 value)
{
    constexpr u64 kHangNs = 10ull * 1000 * 1000 * 1000;
    const VkResult result = line.Wait(vk, value, kHangNs);
    if (result == VK_TIMEOUT)
    {
        if (!m_hangTold.exchange(true, std::memory_order_relaxed))
        {
            Log("! timeline wait for %llu timed out (GPU hang?)", static_cast<unsigned long long>(value));
            TellScopes();
        }
    }
    else
        ReportLost(result);
    return result == VK_SUCCESS;
}

// ---- the scopes the card passes -----------------------------------------------------------------

void Device::OpenTrail()
{
    if (!bufferMarkers || !g_vk.vkCmdWriteBufferMarker2AMD)
        return;
    // Coherent system memory: what the card wrote is there to read however it ended.
    gvk::BufferDesc desc{};
    desc.ByteWidth = u32(xraccount::ScopeTrail::kMarkBytes);
    desc.Usage = gvk::USAGE_STAGING;
    desc.CPUAccessFlags = gvk::CPU_ACCESS_WRITE;
    if (gvk::Failed(Buffer::Create(this, desc, nullptr, &trailMarks)))
    {
        trailMarks = nullptr;
        return;
    }
    std::memset(trailMarks->memory.cpu, 0, xraccount::ScopeTrail::kMarkBytes);
    trail.Open(trailMarks->memory.cpu);
}

void Device::CloseTrail()
{
    trail.Close();
    if (trailMarks)
        trailMarks->Release();
    trailMarks = nullptr;
}

void Device::TellScopes()
{
    TellQueue(vk, "the frames", timeline);
    TellQueue(vk, "the uploads of new resources", init.timeline());
    TellQueue(vk, "the uploads on the graphics queue", initGraphics.timeline());
    if (!trail.On())
    {
        Log("! the pass the card stands in is not known: it marks none (%s)",
            disabledFeatures & NativeFeatureMarks ? "-vk_no_marks" : "the driver lacks VK_AMD_buffer_marker");
        return;
    }
    u32 count = 0;
    const char* finished = trail.Unfinished([&count](const char* name, u32 depth) {
        if (!count++)
            Log("! the passes the card began and did not finish, in the order of the frame:");
        if (count <= kToldScopes)
            Log("!   %*s%s", int(depth * 2), "", name);
    });
    if (!count)
        Log("! the card finished every pass it began");
    else if (count > kToldScopes)
        Log("!   and %u more", count - kToldScopes);
    if (finished)
        Log("! the last pass it finished: %s", finished);
}

// ---- the driver's account -----------------------------------------------------------------------

void Device::TellFault()
{
    if (!deviceFault || !g_vk.vkGetDeviceFaultInfoEXT)
    {
        Log("! the driver gives no account of the fault (VK_EXT_device_fault)");
        return;
    }
    VkDeviceFaultAddressInfoEXT addresses[kToldFaults]{};
    VkDeviceFaultVendorInfoEXT codes[kToldFaults]{};
    VkDeviceFaultCountsEXT counts{VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT};
    counts.addressInfoCount = counts.vendorInfoCount = kToldFaults;
    VkDeviceFaultInfoEXT fault{VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT};
    fault.pAddressInfos = addresses;
    fault.pVendorInfos = codes;
    const VkResult result = g_vk.vkGetDeviceFaultInfoEXT(vk, &counts, &fault);
    if (result != VK_SUCCESS && result != VK_INCOMPLETE)
    {
        Log("! the driver's account of the fault failed: %s", ResultText(result));
        return;
    }
    Log("! the driver's account of the fault: %s", *fault.description ? fault.description : "no description");
    for (u32 i = 0; i < (std::min)(counts.addressInfoCount, kToldFaults); ++i)
    {
        const VkDeviceFaultAddressInfoEXT& at = addresses[i];
        const char* what = WhatOf(at.addressType);
        if (!what)
            continue;
        Log("!   %s at 0x%llX, known to %llu bytes", what, static_cast<unsigned long long>(at.reportedAddress),
            static_cast<unsigned long long>((std::max)(at.addressPrecision, VkDeviceSize(1))));
        if (IsData(at.addressType))
            TellBuffersAt(at.reportedAddress, at.addressPrecision);
    }
    for (u32 i = 0; i < (std::min)(counts.vendorInfoCount, kToldFaults); ++i)
        Log("!   %s: code 0x%llX, data 0x%llX", *codes[i].description ? codes[i].description : "the driver's own",
            static_cast<unsigned long long>(codes[i].vendorFaultCode), static_cast<unsigned long long>(codes[i].vendorFaultData));
}

void Device::TellBuffersAt(u64 address, u64 precision)
{
    using xraccount::GoneBuffers;
    using xraccount::Nearness;
    struct Match
    {
        Nearness nearness = Nearness::Apart;
        GoneBuffers::Entry buffer;
    };
    Match stands, stood;
    const auto offer = [address, precision](Match& best, u64 at, u64 size) {
        const Nearness nearness = xraccount::NearnessOf(address, precision, at, size);
        if (nearness <= best.nearness)
            return false;
        best.nearness = nearness;
        best.buffer.address = at;
        best.buffer.size = size;
        return true;
    };
    {
        std::lock_guard lock(censusLock);
        for (const Resource* r : census)
        {
            if (r->address && offer(stands, r->address, r->memory.size))
            {
                stands.buffer.creator = r->creator;
                std::memcpy(stands.buffer.name, r->censusName, sizeof(stands.buffer.name));
            }
        }
        for (const HostBuffer& host : hostBuffers)
        {
            if (offer(stands, host.address, host.size))
            {
                stands.buffer.creator = nullptr;
                std::memcpy(stands.buffer.name, kHostBufferName, sizeof(kHostBufferName));
            }
        }
        // The newest first: the last one that stood there stays.
        gone.Each([&](const GoneBuffers::Entry& entry) {
            if (offer(stood, entry.address, entry.size))
                stood.buffer = entry;
        });
    }
    const auto tell = [](const Match& match, const char* state) {
        const GoneBuffers::Entry& b = match.buffer;
        Log("!     %s%s%s: %llu bytes from 0x%llX", match.nearness == Nearness::Holds ? "" : "close by, ",
            *b.name ? b.name : CreatorOf(b.creator).c_str(), state, static_cast<unsigned long long>(b.size),
            static_cast<unsigned long long>(b.address));
    };
    if (stands.nearness != Nearness::Apart)
        tell(stands, "");
    if (stood.nearness != Nearness::Apart)
    {
        char state[64];
        std::snprintf(state, sizeof(state), ", given back %llu frames before", static_cast<unsigned long long>(
            frame.load(std::memory_order_relaxed) - stood.buffer.frame));
        tell(stood, state);
    }
    if (stands.nearness == Nearness::Apart && stood.nearness == Nearness::Apart)
        Log("!     no buffer stands there and none of the last ones stood there");
}

// ---- the pages and blocks the processor writes --------------------------------------------------

void Device::HostCounted(VkBuffer buffer, VkDeviceSize size)
{
    VkBufferDeviceAddressInfo info{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    info.buffer = buffer;
    const VkDeviceAddress address = g_vk.vkGetBufferDeviceAddress(vk, &info);
    std::lock_guard lock(censusLock);
    try
    {
        hostBuffers.push_back({buffer, address, size});
    }
    catch (const std::bad_alloc&)
    {
        // The account does not know the buffer; nothing else reads the list.
    }
}

void Device::HostUncounted(VkBuffer buffer)
{
    std::lock_guard lock(censusLock);
    const auto it = std::find_if(hostBuffers.begin(), hostBuffers.end(), [buffer](const HostBuffer& h) { return h.buffer == buffer; });
    if (it == hostBuffers.end())
        return;
    gone.Note(it->address, it->size, frame.load(std::memory_order_relaxed), nullptr, kHostBufferName);
    *it = hostBuffers.back();
    hostBuffers.pop_back();
}
} // namespace gvk::impl
