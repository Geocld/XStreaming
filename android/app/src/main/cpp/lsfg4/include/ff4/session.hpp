// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <vulkan/vulkan.h>
#include <cstdint>
#include <memory>
#include <vector>

namespace ff4 {
struct Device {
    VkPhysicalDevice physical;
    VkDevice device;
    // Optional. Android may submit a private, synchronous startup probe.
    // The caller must hold exclusive queue access during construction.
    VkQueue probeQueue = VK_NULL_HANDLE;
    uint32_t probeFamily = 0;
    int pyramidMode = 0; // Test build: 0 auto, 1 original, 2 tiled.
    bool mixedWeightDots = false;
    bool edgeGuard = false;
};
struct Config {
    VkExtent2D extent;
    float flowScale = 1.0f;
    uint32_t multiplier = 2;
};
struct Images {
    // Borrowed RGBA8 UNORM images, one mip, one layer, GENERAL during dispatch.
    VkImage input;
    VkImage alternate = VK_NULL_HANDLE;
    // One or two banks, each containing multiplier - 1 outputs in time order.
    std::vector<VkImage> outputs;
};
enum class Step { seed, advance, interpolate };

// Enable all three on Vulkan 1.1 only. Vulkan 1.2 promotes them to core.
inline constexpr const char* extensions11[] = {
    VK_KHR_SHADER_FLOAT_CONTROLS_EXTENSION_NAME,
    VK_KHR_SPIRV_1_4_EXTENSION_NAME,
    VK_KHR_VULKAN_MEMORY_MODEL_EXTENSION_NAME,
};
// Capability check for device selection. Enable the documented features at device creation.
bool supports(VkPhysicalDevice physical);
bool accepts(const std::vector<uint8_t>& file);
class Session {
  public:
    Session(Device device, Config config, const Images& images, const std::vector<uint8_t>& file);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Record into an open primary command buffer. Caller serializes submissions.
    // Start at bank 0 with seed. Toggle bank at each successive input.
    // Returns the index of the first output in Images::outputs and the number written.
    struct Range {
        uint32_t first, count;
    };
    Range record(VkCommandBuffer cmd, uint32_t bank, Step step, bool alternate = false) const;
    VkDeviceSize allocatedBytes() const;
    bool usesTiledPyramid() const;

  private:
    struct State;
    std::unique_ptr<State> state;
};
} // namespace ff4