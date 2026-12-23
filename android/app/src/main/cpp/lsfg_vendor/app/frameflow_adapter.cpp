#include "frameflow_adapter.hpp"
#include <vulkan/vulkan_android.h>
#include <frameflow/engine.hpp>
#include <android/log.h>
#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <vector>

extern "C" void frameFlowGetFeatures2(VkPhysicalDevice physical, VkPhysicalDeviceFeatures2* features) {
    // The Android loader is already a dependency of this shared library.
    // Leave the zero-initialized feature query untouched on older loaders.
    static const auto query = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(
        dlsym(RTLD_DEFAULT, "vkGetPhysicalDeviceFeatures2"));
    if (query) query(physical, features);
}

namespace lsfg_android {
namespace {
constexpr char tag[] = "FrameFlowVK";
using Clock = std::chrono::steady_clock;

struct Ownership {
    uint32_t family;
    bool direct;
};

#if defined(FRAMEFLOW_DIRECT_AHB) && FRAMEFLOW_DIRECT_AHB
bool supportsDirect(VkPhysicalDevice physical, VkDevice device, VkExtent2D extent,
                    AHardwareBuffer* const* buffers, unsigned count) {
    const auto query = reinterpret_cast<PFN_vkGetPhysicalDeviceImageFormatProperties2>(
        dlsym(RTLD_DEFAULT, "vkGetPhysicalDeviceImageFormatProperties2"));
    const auto inspect = reinterpret_cast<PFN_vkGetAndroidHardwareBufferPropertiesANDROID>(
        vkGetDeviceProcAddr(device, "vkGetAndroidHardwareBufferPropertiesANDROID"));
    if (!query || !inspect || !buffers) return false;
    // Match ahb_image_bridge.cpp. The AHB externalFormat sampling feature
    // mask is not the feature mask for a concrete RGBA8 storage view.
    VkPhysicalDeviceExternalImageFormatInfo external{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO};
    external.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID;
    VkPhysicalDeviceImageFormatInfo2 info{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2};
    info.pNext = &external;
    info.format = VK_FORMAT_R8G8B8A8_UNORM;
    info.type = VK_IMAGE_TYPE_2D;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT |
                 VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    VkExternalImageFormatProperties ext{VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES};
    VkImageFormatProperties2 props{VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2};
    props.pNext = &ext;
    if (query(physical, &info, &props) != VK_SUCCESS ||
        !(ext.externalMemoryProperties.externalMemoryFeatures & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT) ||
        extent.width > props.imageFormatProperties.maxExtent.width ||
        extent.height > props.imageFormatProperties.maxExtent.height) return false;
    for (unsigned i = 0; i < count; ++i) {
        VkAndroidHardwareBufferFormatPropertiesANDROID format{
            VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_FORMAT_PROPERTIES_ANDROID};
        VkAndroidHardwareBufferPropertiesANDROID buffer{
            VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID};
        buffer.pNext = &format;
        if (!buffers[i] || inspect(device, buffers[i], &buffer) != VK_SUCCESS ||
            format.format != info.format) return false;
    }
    return true;
}
#endif

// AHB hand-off is GENERAL/EXTERNAL in both modes. The direct output can
// be read as well as written by the compute guard before its final fence.
void transferOwnership(VkCommandBuffer cb, VkImage image, bool acquire,
                       bool input, void* user) {
    const auto [family, direct] = *static_cast<const Ownership*>(user);
    const bool storage = direct && !input;
    const auto stage = storage ? VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT : VK_PIPELINE_STAGE_TRANSFER_BIT;
    const VkAccessFlags access = storage ? VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT
        : input ? VK_ACCESS_TRANSFER_READ_BIT : VK_ACCESS_TRANSFER_WRITE_BIT;
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.image = image;
    b.oldLayout = b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    b.srcQueueFamilyIndex = acquire ? VK_QUEUE_FAMILY_EXTERNAL : family;
    b.dstQueueFamilyIndex = acquire ? family : VK_QUEUE_FAMILY_EXTERNAL;
    if (acquire) b.dstAccessMask = access;
    else b.srcAccessMask = access;
    vkCmdPipelineBarrier(cb,
        acquire ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : stage,
        acquire ? stage : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
        0, 0, nullptr, 0, nullptr, 1, &b);
}

std::vector<uint8_t> readDll(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto length = file.tellg();
    if (length <= 0 || length > 64 * 1024 * 1024)
        throw std::runtime_error("Cannot open lsfg-vk.dll or invalid size");
    std::vector<uint8_t> bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), length))
        throw std::runtime_error("Cannot read lsfg-vk.dll");
    return bytes;
}
} // namespace

struct FrameFlowAdapter::Impl {
    Ownership ownership{};
    int guard{};
    unsigned factor{};
    unsigned measuredFactor{};
    Clock::time_point start;
    std::array<double, 120> samples{};
    unsigned collected{};
    frameflow::Engine engine;

    void record() {
        samples[collected++] = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        if (collected < samples.size()) return;
        std::sort(samples.begin(), samples.end());
        const double mean = std::accumulate(samples.begin(), samples.end(), 0.0) / samples.size();
        __android_log_print(ANDROID_LOG_INFO, tag,
            "guard=%d factor=%u pairs=%zu submit_to_final_fence_ms mean=%.3f p50=%.3f p95=%.3f",
            int(guard), factor, samples.size(), mean, samples[59], samples[113]);
        collected = 0;
    }
};

FrameFlowAdapter::~FrameFlowAdapter() { delete state; }

bool FrameFlowAdapter::init(VkPhysicalDevice physical, VkDevice device, VkQueue queue, uint32_t family,
                            const char* path, VkExtent2D extent, const VkImage* outputs,
                            AHardwareBuffer* const* buffers, unsigned count,
                            float inverseScale, bool half, bool performance, int guard, int pyramidMode, bool* selectedTiled,
                            char* error, std::size_t errorCapacity) noexcept {
    try {
        auto s = std::make_unique<Impl>();
        s->ownership.family = family;
        s->guard = guard;
        frameflow::Config config{extent, inverseScale, half, performance};
        config.reuseCommands = true;
        config.staticGuard = guard != 0;
        config.lightGuard = guard == 2;
        config.tiled = pyramidMode == 2;
        config.autoPyramid = pyramidMode == 0;
        frameflow::PyramidResult result{};
        config.externalBarrier = transferOwnership;
        config.user = &s->ownership;
        const auto dll = readDll(path);
        const std::vector<VkImage> targets(outputs, outputs + count);
#if defined(FRAMEFLOW_DIRECT_AHB) && FRAMEFLOW_DIRECT_AHB
        if (supportsDirect(physical, device, extent, buffers, count)) {
            config.directOutput = s->ownership.direct = true;
            try {
                result = s->engine.init({physical, device, queue, family}, config, dll, targets);
            } catch (const std::exception& e) {
                // The startup probe only touches private textures. No AHB ownership transfers.
                __android_log_print(ANDROID_LOG_WARN, tag, "Direct AHB init failed, using copy: %s", e.what());
                config.directOutput = s->ownership.direct = false;
            }
        } else {
            __android_log_print(ANDROID_LOG_WARN, tag, "Direct AHB RGBA8 storage unsupported, using copy");
        }
#else
        (void)buffers;
#endif
        if (!s->ownership.direct)
            result = s->engine.init({physical, device, queue, family}, config, dll, targets);
        *selectedTiled = result.tiled;
        state = s.release();
        __android_log_print(ANDROID_LOG_INFO, tag,
            "FrameFlow-VK active guard=%d extent=%ux%u capacity=%u fp16=%d performance=%d direct=%d reuse=1 pyramid=%s probe_us=%.1f/%.1f",
            int(guard), extent.width, extent.height, count + 1, int(half), int(performance), int(config.directOutput),
            result.tiled ? "tiled" : "original", result.originalUs, result.tiledUs);
        return true;
    } catch (const std::exception& e) {
        std::snprintf(error, errorCapacity, "FrameFlow-VK: %s", e.what());
        __android_log_print(ANDROID_LOG_ERROR, tag, "%s", error);
        return false;
    }
}

bool FrameFlowAdapter::submit(VkImage current, unsigned factor) noexcept {
    try {
        // Never mix different interpolation costs in one timing window.
        if (factor > 1 && factor != state->measuredFactor) {
            state->collected = 0;
            state->measuredFactor = factor;
        }
        state->factor = factor;
        state->start = Clock::now();
        state->engine.submit(current, factor);
        return true;
    } catch (const std::exception& e) {
        __android_log_print(ANDROID_LOG_ERROR, tag, "Submit failed: %s", e.what());
        return false;
    }
}

bool FrameFlowAdapter::wait(unsigned pass) noexcept {
    try {
        state->engine.wait(pass);
        if (state->factor > 1 && pass + 2 == state->factor) state->record();
        return true;
    } catch (const std::exception& e) {
        __android_log_print(ANDROID_LOG_ERROR, tag, "Wait failed: %s", e.what());
        return false;
    }
}

} // namespace lsfg_android
