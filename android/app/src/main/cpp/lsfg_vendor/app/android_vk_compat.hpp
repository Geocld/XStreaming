#pragma once

#include <vulkan/vulkan_core.h>
#include <vulkan/vulkan_android.h>

#include <algorithm>
#include <span>
#include <string_view>

namespace lsfg_android::vk_compat {

// SPIR-V 1.4 requires shader float controls. Vulkan 1.2 promotes all three.
inline constexpr const char *extensions11[] = {
    VK_KHR_SHADER_FLOAT_CONTROLS_EXTENSION_NAME,
    VK_KHR_SPIRV_1_4_EXTENSION_NAME,
    VK_KHR_VULKAN_MEMORY_MODEL_EXTENSION_NAME,
};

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

} // namespace lsfg_android::vk_compat
