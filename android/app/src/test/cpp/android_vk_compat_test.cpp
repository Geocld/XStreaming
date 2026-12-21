#include "../../main/cpp/lsfg_vendor/app/android_vk_compat.hpp"
using namespace lsfg_android::vk_compat;

constexpr VkExtensionProperties available[] = {
    {VK_KHR_SHADER_FLOAT_CONTROLS_EXTENSION_NAME, 1},
    {VK_KHR_SPIRV_1_4_EXTENSION_NAME, 1},
    {VK_KHR_VULKAN_MEMORY_MODEL_EXTENSION_NAME, 3},
};
static_assert(!missingExtension(available, extensions11));
static_assert(std::string_view(missingExtension(std::span(available).first(2), extensions11))
              == VK_KHR_VULKAN_MEMORY_MODEL_EXTENSION_NAME);
static_assert(std::string_view(missingExtension(std::span(available).first(1), extensions11))
              == VK_KHR_SPIRV_1_4_EXTENSION_NAME);
static_assert(std::string_view(missingExtension({}, extensions11))
              == VK_KHR_SHADER_FLOAT_CONTROLS_EXTENSION_NAME);
static_assert(missingExtension(available, directExtensions));
