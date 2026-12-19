#pragma once

#include <vulkan/vulkan_core.h>
#include <vulkan/vulkan_android.h>

#include <algorithm>
#include <span>
#include <string_view>

namespace lsfg_android::vk_compat {

// A smoke build may exercise the extension path on a newer phone. Never
// advertise a version above the loader or change the legacy DLL's own device.
#if defined(XSTREAMING_TEST_VULKAN_11) && XSTREAMING_TEST_VULKAN_11
inline constexpr bool test11 = true;
#else
inline constexpr bool test11 = false;
#endif

constexpr uint32_t instanceApi(uint32_t loader, bool direct) {
    return std::min(loader, direct && test11 ? VK_API_VERSION_1_1 : VK_API_VERSION_1_2);
}

// Device features promoted in Vulkan 1.2 still need an explicit feature
// query. On 1.1 the corresponding KHR extension ALSO needs to be enabled.
enum class FeaturePath { unavailable, khr, core };

constexpr FeaturePath promoted12(uint32_t api, bool hasExtension) {
    if (api >= VK_API_VERSION_1_2) return FeaturePath::core;
    if (api >= VK_API_VERSION_1_1 && hasExtension) return FeaturePath::khr;
    return FeaturePath::unavailable;
}

// VK_ANDROID_external_memory_android_hardware_buffer depends on
// VK_EXT_queue_family_foreign and the external-memory, dedicated-allocation
// and YCbCr facilities promoted to core 1.1. The RGBA-only bridge never
// creates a sampler conversion. Direct shaders run on the bridge device
// using ordinary queue submits, barriers and fences; no FD export is needed.
inline constexpr const char *directExtensions[] = {
    VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME,
    VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME,
};

constexpr bool hasExtension(std::span<const VkExtensionProperties> extensions, std::string_view name) {
    for (const auto &ext : extensions)
        if (name == ext.extensionName) return true;
    return false;
}

constexpr const char *missingExtension(std::span<const VkExtensionProperties> available,
                                       std::span<const char *const> required) {
    for (const auto *name : required)
        if (!hasExtension(available, name)) return name;
    return nullptr;
}

constexpr const char *missingDirectFeature(bool fp16, const VkPhysicalDeviceFeatures &features,
                                           const VkPhysicalDeviceShaderFloat16Int8Features &half) {
    if (!features.shaderStorageImageExtendedFormats) return "shaderStorageImageExtendedFormats";
    if (fp16 && !half.shaderFloat16) return "shaderFloat16";
    return nullptr;
}

struct Limit {
    const char *name;
    uint32_t available, required;
};

constexpr Limit missingDirectLimit(const VkPhysicalDeviceLimits &limits) {
    // The direct renderer binds 111 sampled + 111 storage images, 3 samplers
    // and 1 uniform. Mipmaps and Beta dispatch 32 x 32 workgroups.
    const Limit checks[] = {
        {"maxPerStageDescriptorSampledImages", limits.maxPerStageDescriptorSampledImages, 111},
        {"maxPerStageDescriptorStorageImages", limits.maxPerStageDescriptorStorageImages, 111},
        {"maxDescriptorSetSampledImages", limits.maxDescriptorSetSampledImages, 111},
        {"maxDescriptorSetStorageImages", limits.maxDescriptorSetStorageImages, 111},
        {"maxPerStageResources", limits.maxPerStageResources, 226},
        {"maxComputeWorkGroupInvocations", limits.maxComputeWorkGroupInvocations, 1024},
        {"maxComputeWorkGroupSize[0]", limits.maxComputeWorkGroupSize[0], 32},
        {"maxComputeWorkGroupSize[1]", limits.maxComputeWorkGroupSize[1], 32},
    };
    for (const auto &check : checks) {
        if (check.available < check.required) return check;
    }
    return {};
}

} // namespace lsfg_android::vk_compat
