#pragma once

#include <vulkan/vulkan.h>
#include <cstdint>
#include <memory>
#include <vector>

namespace frameflow {

// All handles are borrowed. The host serializes access to this compute queue.
struct Device {
    VkPhysicalDevice physical;
    VkDevice device;
    VkQueue queue;
    uint32_t family;
};

struct Config {
    VkExtent2D extent;
    float inverseScale = 1.f;
    bool fp16 = false;
    bool performance = false;
    bool directOutput = false;
    bool reuseCommands = false;
    bool staticGuard = false;  // Experimental, requires FRAMEFLOW_STATIC_GUARD.
    // Optional host-owned image transitions recorded in the primary buffer.
    // Called on acquire/release around each input read and each output write.
    void (*externalBarrier)(VkCommandBuffer, VkImage, bool acquire, bool isInput, void* user) = nullptr;
    void* user = nullptr;
    bool tiled = false;
    bool autoPyramid = false; // Probe both kernels on the supplied queue during init.
    bool lightGuard = false; // When staticGuard is on, use only background reconstruction.
};

struct PyramidResult {
    bool tiled;
    double originalUs, tiledUs; // Zero for manual selection or unavailable timing.
};

// Single producer. Caller supplies ordinary RGBA8 images in GENERAL layout
// owned by the compute queue family. See README for the synchronization contract.
class Engine {
public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // One to three output images set the maximum factor. The DLL is needed
    // only during init. Invalid arguments and Vulkan failures throw exceptions.
    PyramidResult init(Device device, Config config, const std::vector<uint8_t>& dll,
              const std::vector<VkImage>& outputs);

    // Submit one real frame. Use factor 1 to seed the history after a gap.
    // For factor N > 1, output i corresponds to time (i + 1) / N.
    // Discard any predictions for the first input.
    void submit(VkImage current, unsigned factor);
    // Wait for an output in [0, factor-2], or pass 0 for a history-only step.
    // Wait for the last pass before the next submit or before reusing the input.
    void wait(unsigned pass);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace frameflow
