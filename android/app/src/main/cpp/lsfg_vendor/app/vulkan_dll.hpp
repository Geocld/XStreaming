#pragma once

#include "ahb_image_bridge.hpp"
#include <memory>
#include <vector>

namespace lsfg_android {

// Android compute path for the Vulkan-specific data file. The driver reads
// SPIR-V resources, never Windows executable code. Owned by the render loop.
class VulkanDll {
public:
    explicit VulkanDll(VulkanSession &vk);
    ~VulkanDll();
    bool init(const char *path, const AhbImage *inputs, const std::vector<AhbImage> &outputs,
              float inverseScale, bool half, bool performance);
    bool submit(int current, bool midpointOnly);
    bool wait(size_t pass);
private:
    struct Impl;
    std::unique_ptr<Impl> state;
};

} // namespace lsfg_android
