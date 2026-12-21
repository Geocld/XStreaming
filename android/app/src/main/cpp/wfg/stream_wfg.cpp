#include "stream_wfg.hpp"

#include "vk_dispatch.h"
#include "wfg_formats.hpp"

#include <android/log.h>

#include <algorithm>
#include <stdexcept>

namespace xstreaming::wfg {
namespace {

constexpr VkFormat kColorFormat = VK_FORMAT_R8G8B8A8_UNORM;
// Once submitted, this command buffer must finish before it can be reset or destroyed. A fixed
// host timeout cannot cancel it and only converts high GPU load into a permanent WFG shutdown.
constexpr uint64_t kFenceTimeoutNs = UINT64_MAX;

#define WFG_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "WFG", __VA_ARGS__)
#define WFG_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "WFG", __VA_ARGS__)

bool formatSupported(
    const DeviceContext& context,
    const char* name,
    VkFormat format
) {
    VkFormatProperties properties{};
    context.getPhysicalDeviceFormatProperties(
        context.physicalDevice,
        format,
        &properties
    );
    const VkFormatFeatureFlags required = formatRequirements(format);
    const VkFormatFeatureFlags available = properties.optimalTilingFeatures;
    const VkFormatFeatureFlags missing = required & ~available;
    WFG_LOGI(
        "caps %s bits=%x need=%x missing=%x",
        name,
        available,
        required,
        missing
    );
    return missing == 0;
}

bool capabilitiesSupported(
    const DeviceContext& context,
    uint32_t width,
    uint32_t height
) {
    VkPhysicalDeviceFeatures features{};
    VkPhysicalDeviceProperties properties{};
    context.getPhysicalDeviceFeatures(context.physicalDevice, &features);
    context.getPhysicalDeviceProperties(context.physicalDevice, &properties);

    const VkPhysicalDeviceLimits& limits = properties.limits;
    const bool limitsSupported =
        limits.maxComputeWorkGroupInvocations >= 64 &&
        limits.maxComputeWorkGroupSize[0] >= 64 &&
        limits.maxComputeWorkGroupSize[1] >= 8 &&
        limits.maxImageDimension2D >= std::max(width, height) &&
        limits.maxImageDimension2D >= 252 * VKR_DIS_MAX_GENERATIONS &&
        limits.maxPerStageDescriptorSamplers >= 8 &&
        limits.maxPerStageDescriptorStorageImages >= 2;

    WFG_LOGI(
        "caps api=%u shaderStorageImageExtendedFormats=%d limits=%d maxImage=%u",
        properties.apiVersion,
        features.shaderStorageImageExtendedFormats,
        limitsSupported,
        limits.maxImageDimension2D
    );

    bool supported =
        properties.apiVersion >= VK_API_VERSION_1_1 &&
        features.shaderStorageImageExtendedFormats &&
        limitsSupported;
    supported &= formatSupported(context, "R32_UINT", VK_FORMAT_R32_UINT);
    supported &= formatSupported(context, "R32F", VK_FORMAT_R32_SFLOAT);
    supported &= formatSupported(context, "RG16F", VK_FORMAT_R16G16_SFLOAT);
    supported &= formatSupported(context, "RG32F", VK_FORMAT_R32G32_SFLOAT);
    supported &= formatSupported(
        context,
        "RGBA16F",
        VK_FORMAT_R16G16B16A16_SFLOAT
    );
    supported &= formatSupported(
        context,
        "RGBA32F",
        VK_FORMAT_R32G32B32A32_SFLOAT
    );
    supported &= formatSupported(context, "RGBA8", kColorFormat);
    return supported;
}

void validateContext(const DeviceContext& context) {
    if (
        context.physicalDevice == VK_NULL_HANDLE ||
        context.device == VK_NULL_HANDLE ||
        context.queue == VK_NULL_HANDLE ||
        context.queueFamilyIndex == UINT32_MAX ||
        context.deviceFunctions == nullptr ||
        context.getDeviceProcAddr == nullptr ||
        context.getPhysicalDeviceFeatures == nullptr ||
        context.getPhysicalDeviceProperties == nullptr ||
        context.getPhysicalDeviceFormatProperties == nullptr ||
        context.getPhysicalDeviceMemoryProperties == nullptr
    ) {
        throw std::invalid_argument("WFG device context incomplete");
    }
}

}  // namespace

StreamWfg::StreamWfg(
    const DeviceContext& context,
    uint32_t width,
    uint32_t height,
    const std::array<VkImage, 3>& images,
    uint32_t flowShortSide,
    uint32_t targetFps,
    float refreshRate
) : context_(context), images_(images), width_(width), height_(height) {
    validateContext(context_);
    if (width_ == 0 || height_ == 0) {
        throw std::invalid_argument("WFG extent is empty");
    }
    if (
        images_[0] == VK_NULL_HANDLE ||
        images_[1] == VK_NULL_HANDLE ||
        images_[2] == VK_NULL_HANDLE
    ) {
        throw std::invalid_argument("WFG image set incomplete");
    }
    if (flowShortSide != 180 && flowShortSide != 252) {
        throw std::invalid_argument("WFG flow profile unsupported");
    }

    WfgInstanceDispatch instanceFunctions{
        .GetDeviceProcAddr = context_.getDeviceProcAddr,
        .GetPhysicalDeviceFormatProperties =
            context_.getPhysicalDeviceFormatProperties,
        .GetPhysicalDeviceMemoryProperties =
            context_.getPhysicalDeviceMemoryProperties,
        .GetPhysicalDeviceProperties = context_.getPhysicalDeviceProperties,
    };
    if (!bindWfgDispatch(instanceFunctions, *context_.deviceFunctions)) {
        throw std::runtime_error("WFG Vulkan dispatch incomplete");
    }
    if (!capabilitiesSupported(context_, width_, height_)) {
        throw std::runtime_error("WFG device capabilities unsupported");
    }

    engine_.reset(vkr_dis_create(context_.device, context_.physicalDevice));
    if (!engine_) {
        throw std::runtime_error("WFG engine creation failed");
    }
    vkr_dis_configure(engine_.get(), flowShortSide, targetFps, refreshRate);
    if (!vkr_dis_prepare(
            engine_.get(),
            width_,
            height_,
            kColorFormat,
            {0, 0, width_, height_}
        )) {
        throw std::runtime_error("WFG engine prepare failed");
    }

    createCommandResources();
    WFG_LOGI(
        "ready work=%ux%u flow=%u target=%u refresh=%.1f",
        width_,
        height_,
        flowShortSide,
        targetFps,
        static_cast<double>(refreshRate)
    );
}

StreamWfg::~StreamWfg() {
    destroyCommandResources();
}

void StreamWfg::createCommandResources() {
    const VolkDeviceTable& fn = *context_.deviceFunctions;
    VkCommandPoolCreateInfo poolInfo{
        VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO
    };
    poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolInfo.queueFamilyIndex = context_.queueFamilyIndex;
    if (fn.vkCreateCommandPool(
            context_.device,
            &poolInfo,
            nullptr,
            &commandPool_
        ) != VK_SUCCESS) {
        throw std::runtime_error("WFG command pool creation failed");
    }

    VkCommandBufferAllocateInfo commandInfo{
        VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO
    };
    commandInfo.commandPool = commandPool_;
    commandInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    commandInfo.commandBufferCount = 1;
    if (fn.vkAllocateCommandBuffers(
            context_.device,
            &commandInfo,
            &commandBuffer_
        ) != VK_SUCCESS) {
        destroyCommandResources();
        throw std::runtime_error("WFG command buffer allocation failed");
    }

    VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if (fn.vkCreateFence(
            context_.device,
            &fenceInfo,
            nullptr,
            &fence_
        ) != VK_SUCCESS) {
        destroyCommandResources();
        throw std::runtime_error("WFG fence creation failed");
    }
}

void StreamWfg::destroyCommandResources() {
    if (context_.deviceFunctions == nullptr || context_.device == VK_NULL_HANDLE) {
        return;
    }
    const VolkDeviceTable& fn = *context_.deviceFunctions;
    if (submissionPending_) {
        fn.vkDeviceWaitIdle(context_.device);
        submissionPending_ = false;
    }
    if (fence_ != VK_NULL_HANDLE) {
        fn.vkDestroyFence(context_.device, fence_, nullptr);
        fence_ = VK_NULL_HANDLE;
    }
    if (commandPool_ != VK_NULL_HANDLE) {
        fn.vkDestroyCommandPool(context_.device, commandPool_, nullptr);
        commandPool_ = VK_NULL_HANDLE;
        commandBuffer_ = VK_NULL_HANDLE;
    }
}

void StreamWfg::process(uint32_t slot, bool reset) {
    if (slot > 1) {
        throw std::invalid_argument("WFG input slot out of range");
    }
    const VolkDeviceTable& fn = *context_.deviceFunctions;
    if (
        fn.vkResetFences(context_.device, 1, &fence_) != VK_SUCCESS ||
        fn.vkResetCommandBuffer(commandBuffer_, 0) != VK_SUCCESS
    ) {
        throw std::runtime_error("WFG command reset failed");
    }

    VkCommandBufferBeginInfo beginInfo{
        VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO
    };
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (fn.vkBeginCommandBuffer(commandBuffer_, &beginInfo) != VK_SUCCESS) {
        throw std::runtime_error("WFG command begin failed");
    }

    if (reset) {
        vkr_dis_reset(engine_.get());
    }
    vkr_dis_plan(engine_.get(), 1, ++frames_);
    vkr_dis_process(
        engine_.get(),
        commandBuffer_,
        images_[slot],
        width_,
        height_,
        reset ? 0 : 1
    );
    if (!reset) {
        vkr_dis_generate_into(
            engine_.get(),
            commandBuffer_,
            0,
            0,
            images_[2],
            VK_NULL_HANDLE,
            width_,
            height_,
            images_[slot]
        );
    }

    if (fn.vkEndCommandBuffer(commandBuffer_) != VK_SUCCESS) {
        throw std::runtime_error("WFG command end failed");
    }
    submitAndWait();
}

void StreamWfg::submitAndWait() {
    const VolkDeviceTable& fn = *context_.deviceFunctions;
    VkSubmitInfo submitInfo{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffer_;
    if (fn.vkQueueSubmit(context_.queue, 1, &submitInfo, fence_) != VK_SUCCESS) {
        throw std::runtime_error("WFG queue submit failed");
    }
    submissionPending_ = true;
    const VkResult waitResult = fn.vkWaitForFences(
        context_.device,
        1,
        &fence_,
        VK_TRUE,
        kFenceTimeoutNs
    );
    if (waitResult != VK_SUCCESS) {
        WFG_LOGE("fence wait failed rc=%d", waitResult);
        throw std::runtime_error("WFG fence wait failed");
    }
    submissionPending_ = false;
}

}  // namespace xstreaming::wfg
