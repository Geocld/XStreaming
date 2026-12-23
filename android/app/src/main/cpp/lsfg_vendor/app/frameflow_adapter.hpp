#pragma once

#include <vulkan/vulkan_core.h>
#include <cstddef>

struct AHardwareBuffer;

namespace lsfg_android {

// No exceptions, STL objects or allocation ownership cross the loader boundary.
// This library calls libvulkan; the Android render loop uses a private volk.
class __attribute__((visibility("default"))) FrameFlowAdapter {
public:
    FrameFlowAdapter() = default;
    ~FrameFlowAdapter();
    FrameFlowAdapter(const FrameFlowAdapter&) = delete;
    FrameFlowAdapter& operator=(const FrameFlowAdapter&) = delete;

    bool init(VkPhysicalDevice physical, VkDevice device, VkQueue queue, uint32_t family,
              const char* path, VkExtent2D extent, const VkImage* outputs,
              AHardwareBuffer* const* buffers, unsigned count,
              float inverseScale, bool half, bool performance, int guard, int pyramidMode, bool* selectedTiled,
              char* error, std::size_t errorCapacity) noexcept;
    bool submit(VkImage current, unsigned factor) noexcept;
    bool wait(unsigned pass) noexcept;
private:
    struct Impl;
    Impl* state = nullptr;
};

} // namespace lsfg_android
