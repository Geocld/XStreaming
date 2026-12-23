#pragma once

#include <vulkan/vulkan_core.h>
#include <cstddef>

struct AHardwareBuffer;

namespace lsfg_android {

// No exceptions, STL objects or allocation ownership cross the loader boundary.
// This library calls libvulkan; the Android render loop uses a private volk.
class __attribute__((visibility("default"))) Lsfg4Adapter {
public:
    Lsfg4Adapter() = default;
    ~Lsfg4Adapter();
    Lsfg4Adapter(const Lsfg4Adapter&) = delete;
    Lsfg4Adapter& operator=(const Lsfg4Adapter&) = delete;

    bool init(VkPhysicalDevice physical, VkDevice device, VkQueue queue, uint32_t family,
              const char* path, const char* cacheDir, VkExtent2D extent, VkImage first, VkImage second, const VkImage* outputs,
              AHardwareBuffer* const* buffers, unsigned count,
              float inverseScale, int pyramidMode, bool mixed, bool* selectedTiled,
              bool legacy, bool classic, bool performance, int edgeGuard,
              char* error, std::size_t errorCapacity) noexcept;
    // The blitter may still own the other bank; this offsets output images only.
    unsigned nextOutput() const noexcept;
    bool submit(VkImage current, unsigned factor) noexcept;
    bool wait(unsigned pass) noexcept;
private:
    struct Impl;
    Impl* state = nullptr;
};

} // namespace lsfg_android
