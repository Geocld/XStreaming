#pragma once

#include <vulkan/vulkan_core.h>

namespace xstreaming::wfg {

// Forward splatting requires an atomic storage key. The float planes are
// sampled manually by WFG and must not be rejected for lacking linear filter.
constexpr VkFormatFeatureFlags formatRequirements(VkFormat format) {
    constexpr auto readWrite =
        VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    constexpr auto linear = VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    switch (format) {
        case VK_FORMAT_R32_UINT:
            return VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT |
                   VK_FORMAT_FEATURE_STORAGE_IMAGE_ATOMIC_BIT;
        case VK_FORMAT_R32_SFLOAT:
        case VK_FORMAT_R32G32_SFLOAT:
        case VK_FORMAT_R16G16_SFLOAT:
        case VK_FORMAT_R32G32B32A32_SFLOAT:
            return readWrite;
        case VK_FORMAT_R8G8B8A8_UNORM:
            return readWrite | linear |
                   VK_FORMAT_FEATURE_BLIT_SRC_BIT |
                   VK_FORMAT_FEATURE_BLIT_DST_BIT;
        default:
            return readWrite | linear;
    }
}

}  // namespace xstreaming::wfg
