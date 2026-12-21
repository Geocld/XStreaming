// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <vulkan/vulkan.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>
#include <stdexcept>

namespace fg4 {
inline constexpr bool fitsPyramid(const VkPhysicalDeviceLimits& l, unsigned side) {
    return l.maxComputeWorkGroupSize[0] >= side && l.maxComputeWorkGroupSize[1] >= side &&
           l.maxComputeWorkGroupInvocations >= side * side &&
           l.maxComputeSharedMemorySize >= 4096;
}

inline constexpr bool preferTiled(double original, double tiled) {
    // Leave headroom for clock changes and differences between the probe and a full frame.
    return original > 0 && tiled > 0 && tiled < 0.85 * original;
}

#ifdef FF4_ANDROID_PYRAMID
inline constexpr uint32_t pyramidCode[] =
#include "ff4_pyramid.inc"
    ;

struct PyramidProbe {
    VkDevice device;
    VkCommandPool pool{};
    VkQueryPool queries{};
    VkFence fence{};
    VkPipeline candidate{};

    ~PyramidProbe() {
        if (fence) vkDestroyFence(device, fence, nullptr);
        if (pool) vkDestroyCommandPool(device, pool, nullptr);
        if (queries) vkDestroyQueryPool(device, queries, nullptr);
        if (candidate) vkDestroyPipeline(device, candidate, nullptr);
    }

    // Measure only the first pass on private, cleared history. No decoder
    // images are acquired. Keep the probe bounded even for large streams.
    template<class Engine>
    bool select(Engine& e) {
        auto& gpu = e.gpu;
        const auto family = gpu.probeFamily;
        uint32_t count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(gpu.physical, &count, nullptr);
        if (family >= count) return false;
        std::vector<VkQueueFamilyProperties> families(count);
        vkGetPhysicalDeviceQueueFamilyProperties(gpu.physical, &count, families.data());
        const auto bits = families[family].timestampValidBits;
        const double period = e.props.limits.timestampPeriod;
        if (bits == 0 || bits > 64 || !(period > 0) || !(families[family].queueFlags & VK_QUEUE_COMPUTE_BIT))
            return false;

        auto& kernel = e.shaders[0];
        if (e.pipeline(kernel.layout, pyramidCode, sizeof(pyramidCode), candidate) != VK_SUCCESS)
            return false;
        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pi.queueFamilyIndex = family;
        if (vkCreateCommandPool(device, &pi, nullptr, &pool) != VK_SUCCESS) return false;
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = pool;
        ai.commandBufferCount = 1;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        VkCommandBuffer cmd{};
        if (vkAllocateCommandBuffers(device, &ai, &cmd) != VK_SUCCESS) return false;
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (vkCreateFence(device, &fi, nullptr, &fence) != VK_SUCCESS) return false;
        // One warm-up per kernel followed by three pairs in alternating order.
        constexpr bool order[] = {false, true, true, false, false, true, true, false};
        constexpr uint32_t samples = 2 * std::size(order);
        VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qi.queryCount = samples;
        if (vkCreateQueryPool(device, &qi, nullptr, &queries) != VK_SUCCESS) return false;

        auto pass = e.graph.steps.front(); // graph built for bank zero
        pass.in[0] = e.graph.originals[1];
        const auto draw = e.bind(pass);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if (vkBeginCommandBuffer(cmd, &bi) != VK_SUCCESS) return false;
        vkCmdResetQueryPool(cmd, queries, 0, samples);
        e.reset(cmd);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, kernel.layout, 0, 1, &draw.set, 0, nullptr);
        uint32_t index = 0;
        for (bool tiled : order) {
            e.sync(cmd);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, tiled ? candidate : kernel.pipeline);
            vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, index++);
            vkCmdDispatch(cmd, std::min(8, draw.groups.w), std::min(6, draw.groups.h), 1);
            vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, index++);
        }
        if (vkEndCommandBuffer(cmd) != VK_SUCCESS) return false;
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cmd;
        if (vkQueueSubmit(gpu.probeQueue, 1, &submit, fence) != VK_SUCCESS) return false;
        if (vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX) != VK_SUCCESS)
            throw std::runtime_error("Vulkan pyramid probe submission failed");

        uint64_t ticks[samples]{};
        if (vkGetQueryPoolResults(device, queries, 0, samples, sizeof(ticks), ticks, sizeof(uint64_t),
                                  VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return false;
        const uint64_t mask = UINT64_MAX >> (64 - bits);
        std::array<double, 3> times[2]{};
        for (unsigned i = 2; i < std::size(order); ++i) {
            auto delta = (ticks[2*i+1] - ticks[2*i]) & mask;
            if (!delta) return false;
            times[order[i]][i/2 - 1] = double(delta) * period / 1000.0;
        }
        for (auto& row : times) std::sort(row.begin(), row.end());
        e.originalUs = times[0][1];
        e.tiledUs = times[1][1];
        if (!preferTiled(e.originalUs, e.tiledUs)) return false;
        std::swap(kernel.pipeline, candidate);
        return true;
    }
};
#endif
} // namespace fg4
