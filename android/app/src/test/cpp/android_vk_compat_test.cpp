// Compile with -std=c++20 -I src/main/cpp/lsfg_vendor/thirdparty/vulkan-headers
// -fsyntax-only, both normally and with -DXSTREAMING_TEST_VULKAN_11=1.
#include "../../main/cpp/lsfg_vendor/app/android_vk_compat.hpp"

using namespace lsfg_android::vk_compat;

static_assert(instanceApi(VK_API_VERSION_1_0, true) < VK_API_VERSION_1_1);
static_assert(instanceApi(VK_API_VERSION_1_1, true) == VK_API_VERSION_1_1);
static_assert(instanceApi(VK_API_VERSION_1_3, false) == VK_API_VERSION_1_2);
static_assert(instanceApi(VK_API_VERSION_1_3, true) ==
              (test11 ? VK_API_VERSION_1_1 : VK_API_VERSION_1_2));
static_assert(promoted12(VK_API_VERSION_1_0, true) == FeaturePath::unavailable);
static_assert(promoted12(VK_API_VERSION_1_1, false) == FeaturePath::unavailable);
static_assert(promoted12(VK_API_VERSION_1_1, true) == FeaturePath::khr);
static_assert(promoted12(VK_API_VERSION_1_2, false) == FeaturePath::core);
static_assert(promoted12(VK_API_VERSION_1_2, true) == FeaturePath::core);

// The direct path does not need external FDs, sync2, timeline semaphores,
// robustness2 or the Vulkan memory model. AHB and its dependency are mandatory.
constexpr VkExtensionProperties minimum[] = {
    {VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME, 1},
    {VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME, 1},
};
static_assert(!missingExtension(minimum, directExtensions));
static_assert(std::string_view(missingExtension(std::span(minimum).first(1), directExtensions)) ==
              VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME);
static_assert(std::string_view(missingExtension(std::span(minimum).last(1), directExtensions)) ==
              VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME);

constexpr auto storage = [] {
    VkPhysicalDeviceFeatures f{};
    f.shaderStorageImageExtendedFormats = VK_TRUE;
    return f;
}();
constexpr auto half = [] {
    VkPhysicalDeviceShaderFloat16Int8Features f{};
    f.shaderFloat16 = VK_TRUE;
    return f;
}();
static_assert(std::string_view(missingDirectFeature(false, {}, {})) == "shaderStorageImageExtendedFormats");
static_assert(std::string_view(missingDirectFeature(true, storage, {})) == "shaderFloat16");
static_assert(!missingDirectFeature(false, storage, {}));
static_assert(!missingDirectFeature(true, storage, half));

constexpr auto limits = [] {
    VkPhysicalDeviceLimits l{};
    l.maxPerStageDescriptorSampledImages = l.maxPerStageDescriptorStorageImages = 111;
    l.maxDescriptorSetSampledImages = l.maxDescriptorSetStorageImages = 111;
    l.maxPerStageResources = 226;
    l.maxComputeWorkGroupInvocations = 1024;
    l.maxComputeWorkGroupSize[0] = l.maxComputeWorkGroupSize[1] = 32;
    return l;
}();
static_assert(!missingDirectLimit(limits).name);

constexpr bool rejects(auto lower) {
    auto l = limits;
    lower(l);
    const auto missing = missingDirectLimit(l);
    return missing.name && missing.available + 1 == missing.required;
}
static_assert(rejects([](auto &l) { --l.maxPerStageDescriptorSampledImages; }));
static_assert(rejects([](auto &l) { --l.maxPerStageDescriptorStorageImages; }));
static_assert(rejects([](auto &l) { --l.maxDescriptorSetSampledImages; }));
static_assert(rejects([](auto &l) { --l.maxDescriptorSetStorageImages; }));
static_assert(rejects([](auto &l) { --l.maxPerStageResources; }));
static_assert(rejects([](auto &l) { --l.maxComputeWorkGroupInvocations; }));
static_assert(rejects([](auto &l) { --l.maxComputeWorkGroupSize[0]; }));
static_assert(rejects([](auto &l) { --l.maxComputeWorkGroupSize[1]; }));
