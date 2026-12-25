// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The swap chain of AMD's frame generation, which this system builds from its sources, without a window: a square that
// moves over a dark picture is presented, and every generated picture must hold it half way between two presented ones.
#include "xrCore/xrCore.h"

#include "Layers/Vulkan/Platform/Surface.h"
#include "xrCore/Platform/Library.h"

#include "tests/check.h"

#include <ffx_vulkan.h>
#include <ffx_framegeneration.h>
#include <vk/ffx_api_framegeneration_vk.h>
#include <vk/ffx_api_vk.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <mutex>
#include <vector>

namespace
{
constexpr u32 width = 320, height = 192, square = 48, step = 8, frames = 24;
constexpr VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkDeviceSize pixels = VkDeviceSize(width) * height;

PFN_vkGetInstanceProcAddr instance_proc;
PFN_vkGetDeviceProcAddr device_proc;

// The swap chain wants four queues of its own and the software driver has one: it gets four names of that one.
enum Name : uintptr_t { Game = 1, AsyncCompute, Present, Acquire };
VkQueue name_of(const Name name) { return reinterpret_cast<VkQueue>(name); }
VkQueue only_queue;
std::mutex queue_lock;
u32 presents; // of the driver's own chain
PFN_vkQueueSubmit queue_submit;
PFN_vkQueuePresentKHR queue_present;
PFN_vkQueueWaitIdle queue_wait;

VkResult VKAPI_PTR locked_submit(VkQueue, u32 count, const VkSubmitInfo* submits, VkFence fence)
{
    std::lock_guard lock(queue_lock);
    return queue_submit(only_queue, count, submits, fence);
}
VkResult VKAPI_PTR locked_present(VkQueue, const VkPresentInfoKHR* info)
{
    std::lock_guard lock(queue_lock);
    ++presents;
    return queue_present(only_queue, info);
}
VkResult VKAPI_PTR locked_wait(VkQueue)
{
    std::lock_guard lock(queue_lock);
    return queue_wait(only_queue);
}
void VKAPI_PTR no_label(VkCommandBuffer, const VkDebugUtilsLabelEXT*) {}
void VKAPI_PTR no_label_end(VkCommandBuffer) {}

PFN_vkVoidFunction VKAPI_PTR shared_device_proc(VkDevice device, const char* name)
{
    if (!strcmp(name, "vkQueueSubmit"))
        return reinterpret_cast<PFN_vkVoidFunction>(&locked_submit);
    if (!strcmp(name, "vkQueuePresentKHR"))
        return reinterpret_cast<PFN_vkVoidFunction>(&locked_present);
    if (!strcmp(name, "vkQueueWaitIdle"))
        return reinterpret_cast<PFN_vkVoidFunction>(&locked_wait);
    if (!strcmp(name, "vkCmdBeginDebugUtilsLabelEXT") || !strcmp(name, "vkCmdInsertDebugUtilsLabelEXT"))
        return reinterpret_cast<PFN_vkVoidFunction>(&no_label);
    if (!strcmp(name, "vkCmdEndDebugUtilsLabelEXT"))
        return reinterpret_cast<PFN_vkVoidFunction>(&no_label_end);
    if (const PFN_vkVoidFunction f = device_proc(device, name))
        return f;
    std::string core = name;
    if (!core.ends_with("KHR"))
        return nullptr;
    core.resize(core.size() - 3);
    return device_proc(device, core.c_str());
}

#define CALL(name) reinterpret_cast<PFN_##name>(shared_device_proc(device, #name))

struct Buffer
{
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    void* data{};
};
struct Image
{
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageCreateInfo info{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
};

// A device of this machine that presents without a window.
struct TestVulkan
{
    VkInstance instance{};
    VkPhysicalDevice physical{};
    VkDevice device{};
    VkSurfaceKHR surface{};
    u32 family{};
    VkCommandPool pool{};
    VkCommandBuffer commands{};
    VkFence fence{};
    VkPhysicalDeviceMemoryProperties memory{};
    std::vector<Buffer> buffers;
    std::vector<Image> images;

    bool start()
    {
        const auto global = [](const char* name) { return instance_proc(nullptr, name); };
        VkApplicationInfo application{ VK_STRUCTURE_TYPE_APPLICATION_INFO };
        application.apiVersion = VK_API_VERSION_1_3;
        const char* extensions[] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME };
        VkInstanceCreateInfo info{ VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
        info.pApplicationInfo = &application;
        info.enabledExtensionCount = u32(std::size(extensions));
        info.ppEnabledExtensionNames = extensions;
        if (reinterpret_cast<PFN_vkCreateInstance>(global("vkCreateInstance"))(&info, nullptr, &instance) != VK_SUCCESS)
            return false;

        const auto get = [&]<typename F>(F& f, const char* name) { f = reinterpret_cast<F>(instance_proc(instance, name)); };
        PFN_vkEnumeratePhysicalDevices enumerate;
        PFN_vkGetPhysicalDeviceQueueFamilyProperties families_of;
        PFN_vkGetPhysicalDeviceFeatures2 features_of;
        PFN_vkGetPhysicalDeviceMemoryProperties memory_of;
        PFN_vkGetPhysicalDeviceProperties properties_of;
        PFN_vkCreateHeadlessSurfaceEXT create_surface;
        PFN_vkCreateDevice create_device;
        get(enumerate, "vkEnumeratePhysicalDevices");
        get(families_of, "vkGetPhysicalDeviceQueueFamilyProperties");
        get(features_of, "vkGetPhysicalDeviceFeatures2");
        get(memory_of, "vkGetPhysicalDeviceMemoryProperties");
        get(properties_of, "vkGetPhysicalDeviceProperties");
        get(create_surface, "vkCreateHeadlessSurfaceEXT");
        get(create_device, "vkCreateDevice");
        get(device_proc, "vkGetDeviceProcAddr");

        u32 count = 1;
        enumerate(instance, &count, &physical);
        if (!physical)
            return false;
        const VkHeadlessSurfaceCreateInfoEXT headless{ VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT };
        if (create_surface(instance, &headless, nullptr, &surface) != VK_SUCCESS)
            return false;
        VkPhysicalDeviceProperties properties;
        properties_of(physical, &properties);
        printf("    on %s\n", properties.deviceName);
        memory_of(physical, &memory);

        std::vector<VkQueueFamilyProperties> families(16);
        count = u32(families.size());
        families_of(physical, &count, families.data());
        const auto drawing = std::ranges::find_if(families, [](const auto& f) {
            return (f.queueFlags & VK_QUEUE_GRAPHICS_BIT) && (f.queueFlags & VK_QUEUE_COMPUTE_BIT);
        });
        if (drawing == families.end())
            return false;
        family = u32(drawing - families.begin());

        VkPhysicalDeviceVulkan13Features features13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
        VkPhysicalDeviceVulkan12Features features12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &features13 };
        VkPhysicalDeviceVulkan11Features features11{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &features12 };
        VkPhysicalDeviceFeatures2 features{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &features11 };
        features_of(physical, &features);
        constexpr float priority = 1.f;
        VkDeviceQueueCreateInfo queues{ VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
        queues.queueFamilyIndex = family;
        queues.queueCount = 1;
        queues.pQueuePriorities = &priority;
        const char* swapchain = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        VkDeviceCreateInfo desc{ VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &features };
        desc.queueCreateInfoCount = desc.enabledExtensionCount = 1;
        desc.pQueueCreateInfos = &queues;
        desc.ppEnabledExtensionNames = &swapchain;
        if (create_device(physical, &desc, nullptr, &device) != VK_SUCCESS)
            return false;

        queue_submit = reinterpret_cast<PFN_vkQueueSubmit>(device_proc(device, "vkQueueSubmit"));
        queue_present = reinterpret_cast<PFN_vkQueuePresentKHR>(device_proc(device, "vkQueuePresentKHR"));
        queue_wait = reinterpret_cast<PFN_vkQueueWaitIdle>(device_proc(device, "vkQueueWaitIdle"));
        CALL(vkGetDeviceQueue)(device, family, 0, &only_queue);

        VkCommandPoolCreateInfo pools{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
        pools.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pools.queueFamilyIndex = family;
        CALL(vkCreateCommandPool)(device, &pools, nullptr, &pool);
        VkCommandBufferAllocateInfo allocate{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
        allocate.commandPool = pool;
        allocate.commandBufferCount = 1;
        CALL(vkAllocateCommandBuffers)(device, &allocate, &commands);
        const VkFenceCreateInfo fences{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
        return CALL(vkCreateFence)(device, &fences, nullptr, &fence) == VK_SUCCESS;
    }

    ~TestVulkan()
    {
        if (device)
        {
            CALL(vkDeviceWaitIdle)(device);
            for (const Buffer& b : buffers)
            {
                CALL(vkDestroyBuffer)(device, b.buffer, nullptr);
                CALL(vkFreeMemory)(device, b.memory, nullptr);
            }
            for (const Image& i : images)
            {
                CALL(vkDestroyImage)(device, i.image, nullptr);
                CALL(vkFreeMemory)(device, i.memory, nullptr);
            }
            CALL(vkDestroyFence)(device, fence, nullptr);
            CALL(vkDestroyCommandPool)(device, pool, nullptr);
            CALL(vkDestroyDevice)(device, nullptr);
        }
        if (surface)
            reinterpret_cast<PFN_vkDestroySurfaceKHR>(instance_proc(instance, "vkDestroySurfaceKHR"))(instance, surface, nullptr);
        if (instance)
            reinterpret_cast<PFN_vkDestroyInstance>(instance_proc(instance, "vkDestroyInstance"))(instance, nullptr);
    }

    VkDeviceMemory allocate(const VkMemoryRequirements& needs, const VkMemoryPropertyFlags wanted) const
    {
        VkMemoryAllocateInfo info{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
        info.allocationSize = needs.size;
        while (info.memoryTypeIndex < memory.memoryTypeCount && (!(needs.memoryTypeBits >> info.memoryTypeIndex & 1) ||
            (memory.memoryTypes[info.memoryTypeIndex].propertyFlags & wanted) != wanted))
            ++info.memoryTypeIndex;
        VkDeviceMemory result{};
        CHECK(CALL(vkAllocateMemory)(device, &info, nullptr, &result) == VK_SUCCESS);
        return result;
    }

    const Buffer make_buffer(const VkDeviceSize size)
    {
        Buffer b;
        VkBufferCreateInfo info{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        info.size = size;
        info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        CALL(vkCreateBuffer)(device, &info, nullptr, &b.buffer);
        VkMemoryRequirements needs;
        CALL(vkGetBufferMemoryRequirements)(device, b.buffer, &needs);
        b.memory = allocate(needs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        CALL(vkBindBufferMemory)(device, b.buffer, b.memory, 0);
        CALL(vkMapMemory)(device, b.memory, 0, size, 0, &b.data);
        return buffers.emplace_back(b);
    }

    const Image make_image(const VkFormat of)
    {
        Image i;
        i.info.imageType = VK_IMAGE_TYPE_2D;
        i.info.format = of;
        i.info.extent = { width, height, 1 };
        i.info.mipLevels = i.info.arrayLayers = 1;
        i.info.samples = VK_SAMPLE_COUNT_1_BIT;
        i.info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        CALL(vkCreateImage)(device, &i.info, nullptr, &i.image);
        VkMemoryRequirements needs;
        CALL(vkGetImageMemoryRequirements)(device, i.image, &needs);
        i.memory = allocate(needs, 0);
        CALL(vkBindImageMemory)(device, i.image, i.memory, 0);
        return images.emplace_back(i);
    }

    void turn(VkCommandBuffer into, const VkImage image, const VkImageLayout from, const VkImageLayout to) const
    {
        VkImageMemoryBarrier barrier{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
        barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        barrier.oldLayout = from;
        barrier.newLayout = to;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        CALL(vkCmdPipelineBarrier)(into, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr,
            0, nullptr, 1, &barrier);
    }

    void fill(const VkImage image, const Buffer& with, const VkImageLayout then) const
    {
        turn(commands, image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        const VkBufferImageCopy copy{ .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { width, height, 1 } };
        CALL(vkCmdCopyBufferToImage)(commands, with.buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        turn(commands, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, then);
    }
};

using Rgba = std::array<u8, 4>;

bool in_square(const u32 x, const u32 y, const u32 left) { return x >= left && x < left + square && y >= 72 && y < 72 + square; }

// The mean column of what is bright, or -1.
float centre_of_bright(const Rgba* picture)
{
    double sum = 0;
    u32 count = 0;
    for (u32 y = 0; y < height; ++y)
    {
        for (u32 x = 0; x < width; ++x)
        {
            if (picture[y * width + x][0] > 128)
            {
                sum += x + 0.5;
                ++count;
            }
        }
    }
    return count ? float(sum / count) : -1.f;
}

struct Generation
{
    TestVulkan* vulkan{};
    ffxContext context{};
    std::vector<Buffer> pictures; // the generated ones, in the order they were asked for
    size_t generated{};
};

// Called by the swap chain inside its Present: the picture is made, and copied for the test.
ffxReturnCode_t generate(ffxDispatchDescFrameGeneration* params, void* user)
{
    Generation& g = *static_cast<Generation*>(user);
    const VkDevice device = g.vulkan->device;
    const ffxReturnCode_t code = ffxDispatch(&g.context, &params->header);
    if (code != FFX_API_RETURN_OK || g.generated == g.pictures.size())
        return code;
    const VkCommandBuffer commands = static_cast<VkCommandBuffer>(params->commandList);
    const VkImage picture = static_cast<VkImage>(params->outputs[0].resource);
    g.vulkan->turn(commands, picture, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
    const VkBufferImageCopy copy{ .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { width, height, 1 } };
    CALL(vkCmdCopyImageToBuffer)(commands, picture, VK_IMAGE_LAYOUT_GENERAL, g.pictures[g.generated++].buffer, 1, &copy);
    return code;
}

void message(const u32 type, const wchar_t* text) { printf("    ffx %u: %ls\n", type, text); }

void generate_between(TestVulkan& vulkan, const bool compose_on_present_queue)
{
    const VkDevice device = vulkan.device;
    presents = 0;
    VkSwapchainKHR chain{};
    ffxContext swap{};
    ffxCreateContextDescFrameGenerationSwapChainVK create{};
    create.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FGSWAPCHAIN_VK;
    create.physicalDevice = vulkan.physical;
    create.device = device;
    create.swapchain = &chain;
    create.createInfo = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    create.createInfo.surface = vulkan.surface;
    create.createInfo.minImageCount = 3;
    create.createInfo.imageFormat = format;
    create.createInfo.imageExtent = { width, height };
    create.createInfo.imageArrayLayers = 1;
    create.createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    create.createInfo.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    create.createInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    create.createInfo.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    create.createInfo.clipped = VK_TRUE;
    create.gameQueue = { name_of(Game), vulkan.family, nullptr };
    create.asyncComputeQueue = { name_of(AsyncCompute), vulkan.family, nullptr };
    create.presentQueue = { name_of(Present), vulkan.family, nullptr };
    create.imageAcquireQueue = { name_of(Acquire), vulkan.family, nullptr };
    ffxCreateContextDescFrameGenerationSwapChainModeVK mode{};
    mode.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FGSWAPCHAIN_MODE_VK;
    mode.composeOnPresentQueue = compose_on_present_queue;
    create.header.pNext = &mode.header;
    ffxCreateContextDescFrameGenerationSwapChainVersionVK swap_version{};
    swap_version.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_VERSION_VK;
    swap_version.version = FFX_FRAMEGENERATION_SWAPCHAIN_VK_VERSION;
    mode.header.pNext = &swap_version.header;
    const ffxReturnCode_t made = ffxCreateContext(&swap, &create.header, nullptr);
    CHECK(made == FFX_API_RETURN_OK && chain, "%u", made);
    if (!chain)
        return;
    ffxQueryDescSwapchainReplacementFunctionsVK functions{};
    functions.header.type = FFX_API_QUERY_DESC_TYPE_FGSWAPCHAIN_FUNCTIONS_VK;
    CHECK(ffxQuery(&swap, &functions.header) == FFX_API_RETURN_OK);

    Generation generation;
    generation.vulkan = &vulkan;
    for (u32 i = 0; i < frames; ++i)
        generation.pictures.push_back(vulkan.make_buffer(pixels * sizeof(Rgba)));
    ffxCreateBackendVKDesc backend{};
    backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
    backend.deviceContext = { device, vulkan.physical, &shared_device_proc };
    ffxCreateContextDescFrameGenerationVersion version{};
    version.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION;
    version.header.pNext = &backend.header;
    version.version = FFX_FRAMEGENERATION_VERSION;
    ffxCreateContextDescFrameGeneration desc{};
    desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
    desc.header.pNext = &version.header;
    desc.flags = FFX_FRAMEGENERATION_ENABLE_ASYNC_WORKLOAD_SUPPORT;
    desc.displaySize = desc.maxRenderSize = { width, height };
    desc.backBufferFormat = ffxApiGetSurfaceFormatVK(format);
    if (const ffxReturnCode_t code = ffxCreateContext(&generation.context, &desc.header, nullptr); code != FFX_API_RETURN_OK)
        return tests::fail(__FILE__, __LINE__, "ffxCreateContext", "%u", code);
    ffxConfigureDescGlobalDebug messages{};
    messages.header.type = FFX_API_CONFIGURE_DESC_TYPE_GLOBALDEBUG;
    messages.effectId = FFX_API_EFFECT_ID_FRAMEGENERATION;
    messages.fpMessage = &message;
    messages.debugLevel = FFX_API_CONFIGURE_GLOBALDEBUG_LEVEL_WARNINGS;
    ffxConfigure(&generation.context, &messages.header);

    u32 count = 0;
    functions.pOutGetSwapchainImagesKHR(device, chain, &count, nullptr);
    std::vector<VkImage> backs(count);
    functions.pOutGetSwapchainImagesKHR(device, chain, &count, backs.data());
    const VkSemaphoreCreateInfo semaphores{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkSemaphore acquired{};
    std::vector<VkSemaphore> drawn(count);
    CALL(vkCreateSemaphore)(device, &semaphores, nullptr, &acquired);
    for (VkSemaphore& s : drawn)
        CALL(vkCreateSemaphore)(device, &semaphores, nullptr, &s);

    const Image depth = vulkan.make_image(VK_FORMAT_R32_SFLOAT), motion = vulkan.make_image(VK_FORMAT_R32G32_SFLOAT);
    const Buffer colours = vulkan.make_buffer(pixels * sizeof(Rgba)), depths = vulkan.make_buffer(pixels * sizeof(float)),
                 motions = vulkan.make_buffer(pixels * 2 * sizeof(float));

    ffxConfigureDescFrameGeneration config{};
    config.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
    config.swapChain = chain;
    config.frameGenerationCallback = &generate;
    config.frameGenerationCallbackUserContext = &generation;
    config.frameGenerationEnabled = config.allowAsyncWorkloads = true;
    config.generationRect = { 0, 0, s32(width), s32(height) };
    ffxDispatchDescFrameGenerationSwapChainWaitForPresentsVK wait{};
    wait.header.type = FFX_API_DISPATCH_DESC_TYPE_FGSWAPCHAIN_WAIT_FOR_PRESENTS_VK;
    for (u32 frame = 0; frame < frames; ++frame)
    {
        const u32 left = 16 + frame * step;
        for (u32 i = 0; i < pixels; ++i)
        {
            const u32 x = i % width, y = i / width;
            const bool on = in_square(x, y, left);
            static_cast<Rgba*>(colours.data)[i] = on ? Rgba{ 230, 230, 230, 255 } : Rgba{ u8(20 + x / 8), u8(20 + y / 8), 30, 255 };
            static_cast<float*>(depths.data)[i] = on ? 0.5f : 0.9f;
            static_cast<float*>(motions.data)[i * 2] = on ? -float(step) : 0.f;
            static_cast<float*>(motions.data)[i * 2 + 1] = 0.f;
        }

        u32 index = 0;
        CHECK(functions.pOutAcquireNextImageKHR(device, chain, UINT64_MAX, acquired, VK_NULL_HANDLE, &index) == VK_SUCCESS);
        config.frameID = frame;
        CHECK(ffxConfigure(&generation.context, &config.header) == FFX_API_RETURN_OK);

        VkCommandBufferBeginInfo begin{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
        CALL(vkBeginCommandBuffer)(vulkan.commands, &begin);
        vulkan.fill(backs[index], colours, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        vulkan.fill(depth.image, depths, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        vulkan.fill(motion.image, motions, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        ffxDispatchDescFrameGenerationPrepareV2 prepare{};
        prepare.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2;
        prepare.frameID = frame;
        prepare.commandList = vulkan.commands;
        prepare.renderSize = { width, height };
        prepare.motionVectorScale = { 1.f, 1.f };
        prepare.frameTimeDelta = 16.f;
        prepare.reset = !frame;
        prepare.cameraNear = 0.2f;
        prepare.cameraFar = 300.f;
        prepare.cameraFovAngleVertical = 1.f;
        prepare.viewSpaceToMetersFactor = 1.f;
        prepare.cameraUp[1] = prepare.cameraRight[0] = prepare.cameraForward[2] = 1.f;
        const auto resource = [](const Image& image) {
            return ffxApiGetResourceVK(image.image, ffxApiGetImageResourceDescriptionVK(image.image, image.info, 0),
                FFX_API_RESOURCE_STATE_COMPUTE_READ);
        };
        prepare.depth = resource(depth);
        prepare.motionVectors = resource(motion);
        CHECK(ffxDispatch(&generation.context, &prepare.header) == FFX_API_RETURN_OK);
        CALL(vkEndCommandBuffer)(vulkan.commands);

        constexpr VkPipelineStageFlags at = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
        VkSubmitInfo submit{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
        submit.waitSemaphoreCount = submit.commandBufferCount = submit.signalSemaphoreCount = 1;
        submit.pWaitSemaphores = &acquired;
        submit.pWaitDstStageMask = &at;
        submit.pCommandBuffers = &vulkan.commands;
        submit.pSignalSemaphores = &drawn[index];
        CHECK(locked_submit(name_of(Game), 1, &submit, vulkan.fence) == VK_SUCCESS);
        VkPresentInfoKHR present{ VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
        present.waitSemaphoreCount = present.swapchainCount = 1;
        present.pWaitSemaphores = &drawn[index];
        present.pSwapchains = &chain;
        present.pImageIndices = &index;
        CHECK(functions.pOutQueuePresentKHR(name_of(Game), &present) == VK_SUCCESS, "frame %u", frame);
        // The presenter leaves out what a newer frame overtakes: no frame overtakes another here.
        CHECK(ffxDispatch(&swap, &wait.header) == FFX_API_RETURN_OK);
        CALL(vkWaitForFences)(device, 1, &vulkan.fence, VK_TRUE, UINT64_MAX);
        CALL(vkResetFences)(device, 1, &vulkan.fence);
    }

    CALL(vkDeviceWaitIdle)(device);
    // The history fills over the first frames.
    for (size_t i = 4; i < generation.generated; ++i)
    {
        const float half_way = 16.f + (float(i) - 0.5f) * step + square / 2.f;
        CHECK_NEAR(centre_of_bright(static_cast<const Rgba*>(generation.pictures[i].data)), half_way, 1.f, "generated picture %zu", i);
    }

    config.frameGenerationEnabled = false;
    config.frameGenerationCallback = nullptr;
    CHECK(ffxConfigure(&generation.context, &config.header) == FFX_API_RETURN_OK);
    CHECK(ffxDestroyContext(&generation.context, nullptr) == FFX_API_RETURN_OK);
    CHECK(ffxDestroyContext(&swap, nullptr) == FFX_API_RETURN_OK);
    // The presenter says that a frame is shown right before it presents it: the last one is counted once its thread ended.
    functions.pOutDestroySwapchainFFXAPI(device, chain, nullptr, chain);
    printf("    %u frames drawn, %zu generated, %u presents\n", frames, generation.generated, presents);
    CHECK(generation.generated == frames, "%zu", generation.generated);
    CHECK(presents == frames + generation.generated, "%u", presents);
    CALL(vkDestroySemaphore)(device, acquired, nullptr);
    for (const VkSemaphore s : drawn)
        CALL(vkDestroySemaphore)(device, s, nullptr);
}
} // namespace

TEST(framegen, fsr_puts_a_frame_between_two)
{
    const Platform::Library library(Platform::vulkan_library());
    instance_proc = library ? library.find<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr") : nullptr;
    TestVulkan vulkan;
    if (!instance_proc || !vulkan.start())
        return tests::skip("no Vulkan that presents without a window");
    const char* missing = nullptr;
    CHECK(ffxSetVulkanCalls(vulkan.instance, instance_proc, vulkan.device, &shared_device_proc, missing), "%s", missing ? missing : "");

    // The swap chain keeps what it composes with for the life of the program: both ways run on one device.
    generate_between(vulkan, true);
    // What a card with one graphics queue does: its compute queue presents and draws nothing.
    generate_between(vulkan, false);
}
