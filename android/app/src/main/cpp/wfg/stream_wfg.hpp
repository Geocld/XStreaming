#pragma once

#include <volk.h>

#include <array>
#include <cstdint>
#include <memory>

#include "vkr_dis.h"

namespace xstreaming::wfg {

struct DeviceContext {
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queueFamilyIndex = UINT32_MAX;
    const VolkDeviceTable* deviceFunctions = nullptr;
    PFN_vkGetDeviceProcAddr getDeviceProcAddr = nullptr;
    PFN_vkGetPhysicalDeviceFeatures getPhysicalDeviceFeatures = nullptr;
    PFN_vkGetPhysicalDeviceProperties getPhysicalDeviceProperties = nullptr;
    PFN_vkGetPhysicalDeviceFormatProperties getPhysicalDeviceFormatProperties = nullptr;
    PFN_vkGetPhysicalDeviceMemoryProperties getPhysicalDeviceMemoryProperties = nullptr;
};

class StreamWfg {
public:
    StreamWfg(
        const DeviceContext& context,
        uint32_t width,
        uint32_t height,
        const std::array<VkImage, 3>& images,
        uint32_t flowShortSide,
        uint32_t targetFps,
        float refreshRate
    );
    ~StreamWfg();

    StreamWfg(const StreamWfg&) = delete;
    StreamWfg& operator=(const StreamWfg&) = delete;

    // slot 0/1 is the newest real frame. reset updates WFG history without
    // publishing the generated image in slot 2.
    void process(uint32_t slot, bool reset);

private:
    using Engine = std::unique_ptr<VkrDis, decltype(&vkr_dis_destroy)>;

    void createCommandResources();
    void destroyCommandResources();
    void submitAndWait();

    DeviceContext context_;
    std::array<VkImage, 3> images_{};
    uint32_t width_ = 0;
    uint32_t height_ = 0;
    uint64_t frames_ = 0;
    Engine engine_{nullptr, vkr_dis_destroy};
    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    VkCommandBuffer commandBuffer_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;
    bool submissionPending_ = false;
};

}  // namespace xstreaming::wfg
