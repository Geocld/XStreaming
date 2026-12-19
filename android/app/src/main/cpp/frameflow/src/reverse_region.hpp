#pragma once

#include <vulkan/vulkan.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace frameflow {

// Independent set for select, crop and merge. Image views, sampler, parameters
// and device are borrowed. The caller orders dispatches and waits before teardown.
class ReverseRegion {
    // One ivec4 region followed by padded VkDispatchIndirectCommand records.
    static constexpr VkDeviceSize boundsBytes = 16 * 18;
    static constexpr VkDescriptorType sampledImage = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    static constexpr VkDescriptorType storageImage = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    static constexpr std::array<VkDescriptorType, 13> types{
        VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_DESCRIPTOR_TYPE_SAMPLER,
        sampledImage, sampledImage, sampledImage, sampledImage, storageImage, storageImage,
        sampledImage, sampledImage, sampledImage, storageImage, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER
    };

    static void check(const char* operation, VkResult result) {
        if (result != VK_SUCCESS)
            throw std::runtime_error(std::string("Reverse region: ") + operation +
                                     " (VkResult " + std::to_string(result) + ")");
    }

    struct State {
        VkDevice device;
        uint32_t count;
        VkBuffer bounds{};
        VkDeviceMemory memory{};
        VkDescriptorSetLayout layout{};
        VkDescriptorPool pool{};
        VkPipelineLayout pipelineLayout{};
        std::array<VkDescriptorSet, 3> sets{};
        std::array<VkPipeline, 3> pipelines{};

        State(VkDevice d, uint32_t n) : device(d), count(n) {}
        State(const State&) = delete;
        State& operator=(const State&) = delete;
        ~State() {
            for (auto p : pipelines) if (p) vkDestroyPipeline(device, p, nullptr);
            if (pipelineLayout) vkDestroyPipelineLayout(device, pipelineLayout, nullptr);
            if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
            if (layout) vkDestroyDescriptorSetLayout(device, layout, nullptr);
            if (bounds) vkDestroyBuffer(device, bounds, nullptr);
            if (memory) vkFreeMemory(device, memory, nullptr);
        }

        // Publish a handle to the destructor only after creation succeeds.
        template<class Handle, class Info, class Create>
        void create(Handle& out, const Info& info, Create fn, const char* name) {
            Handle handle{};
            check(name, fn(device, &info, nullptr, &handle));
            out = handle;
        }

        void makeBounds(VkPhysicalDevice physical) {
            VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            info.size = boundsBytes;
            info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
                         VK_BUFFER_USAGE_TRANSFER_DST_BIT;
            create(bounds, info, vkCreateBuffer, "vkCreateBuffer");
            VkMemoryRequirements req;
            vkGetBufferMemoryRequirements(device, bounds, &req);
            VkPhysicalDeviceMemoryProperties props;
            vkGetPhysicalDeviceMemoryProperties(physical, &props);
            for (uint32_t i = 0; i < props.memoryTypeCount; ++i) {
                if (!(req.memoryTypeBits & (1u << i)) ||
                    !(props.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) continue;
                VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
                alloc.allocationSize = req.size;
                alloc.memoryTypeIndex = i;
                create(memory, alloc, vkAllocateMemory, "vkAllocateMemory");
                check("vkBindBufferMemory", vkBindBufferMemory(device, bounds, memory, 0));
                return;
            }
            throw std::runtime_error("Reverse region: no device-local buffer memory");
        }

        void makeSets(VkBuffer params, VkSampler sampler, const std::array<VkImageView, 9>& views,
                      const std::vector<VkImageView>& targets) {
            std::array<VkDescriptorSetLayoutBinding, types.size()> slots{};
            for (uint32_t i = 0; i < types.size(); ++i)
                slots[i] = {i, types[i], 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
            VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
            sl.bindingCount = static_cast<uint32_t>(slots.size());
            sl.pBindings = slots.data();
            create(layout, sl, vkCreateDescriptorSetLayout, "vkCreateDescriptorSetLayout");

            const VkDescriptorPoolSize sizes[]{
                {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, count}, {VK_DESCRIPTOR_TYPE_SAMPLER, count},
                {sampledImage, 7 * count}, {storageImage, 3 * count},
                {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, count}
            };
            VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            pi.maxSets = count;
            pi.poolSizeCount = 5;
            pi.pPoolSizes = sizes;
            create(pool, pi, vkCreateDescriptorPool, "vkCreateDescriptorPool");
            const VkDescriptorSetLayout layouts[]{layout, layout, layout};
            VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            ai.descriptorPool = pool;
            ai.descriptorSetCount = count;
            ai.pSetLayouts = layouts;
            check("vkAllocateDescriptorSets", vkAllocateDescriptorSets(device, &ai, sets.data()));

            const VkDescriptorBufferInfo constants{params, 0, 24};
            const VkDescriptorBufferInfo region{bounds, 0, boundsBytes};
            std::array<VkDescriptorImageInfo, types.size()> images{};
            images[1].sampler = sampler;
            for (size_t i = 0; i < views.size(); ++i)
                images[i + 2] = {VK_NULL_HANDLE, views[i], VK_IMAGE_LAYOUT_GENERAL};
            for (uint32_t pass = 0; pass < count; ++pass) {
                images[11] = {VK_NULL_HANDLE, targets[pass], VK_IMAGE_LAYOUT_GENERAL};
                std::array<VkWriteDescriptorSet, types.size()> writes{};
                for (uint32_t i = 0; i < types.size(); ++i) {
                    auto& write = writes[i];
                    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                    write.dstSet = sets[pass];
                    write.dstBinding = i;
                    write.descriptorType = types[i];
                    write.descriptorCount = 1;
                    if (i == 0) write.pBufferInfo = &constants;
                    else if (i == 12) write.pBufferInfo = &region;
                    else write.pImageInfo = &images[i];
                }
                vkUpdateDescriptorSets(device, static_cast<uint32_t>(writes.size()), writes.data(), 0, nullptr);
            }
            VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
            li.setLayoutCount = 1;
            li.pSetLayouts = &layout;
            create(pipelineLayout, li, vkCreatePipelineLayout, "vkCreatePipelineLayout");
        }

        template<std::size_t N>
        void pipeline(unsigned kernel, const uint32_t (&code)[N], const char* name) {
            VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            sm.codeSize = sizeof(code);
            sm.pCode = code;
            VkShaderModule module{};
            create(module, sm, vkCreateShaderModule, "vkCreateShaderModule");
            VkComputePipelineCreateInfo pi{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
            pi.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            pi.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
            pi.stage.module = module;
            pi.stage.pName = "main";
            pi.layout = pipelineLayout;
            auto result = vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &pi, nullptr, &pipelines[kernel]);
            vkDestroyShaderModule(device, module, nullptr);
            check(name, result);
        }
    };
    std::unique_ptr<State> state;

public:
    void init(VkPhysicalDevice physical, VkDevice device, VkBuffer params, VkSampler sampler,
              VkImageView pair, VkImageView wide, VkImageView nearField, VkImageView scores,
              VkImageView croppedPair, VkImageView reversed, VkImageView revWide,
              VkImageView revNear, VkImageView revScores, const std::vector<VkImageView>& targets) {
        if (targets.empty() || targets.size() > 3)
            throw std::invalid_argument("Reverse region needs 1-3 targets");
        auto next = std::make_unique<State>(device, static_cast<uint32_t>(targets.size()));
        next->makeBounds(physical);
        next->makeSets(params, sampler, {pair, wide, nearField, scores, croppedPair, reversed,
                                        revWide, revNear, revScores}, targets);
        static constexpr uint32_t selectCode[] =
#include "region_select.inc"
        ;
        static constexpr uint32_t cropCode[] =
#include "region_crop.inc"
        ;
        static constexpr uint32_t mergeCode[] =
#include "region_merge.inc"
        ;
        next->pipeline(0, selectCode, "select pipeline");
        next->pipeline(1, cropCode, "crop pipeline");
        next->pipeline(2, mergeCode, "merge pipeline");
        state.swap(next);
    }

    using Grids = std::array<std::array<uint32_t, 4>, 17>;

    void prepare(VkCommandBuffer cb, const Grids& grids) const {
        static_assert(sizeof(grids) == boundsBytes - 16);
        vkCmdFillBuffer(cb, state->bounds, 0, 16, 0);
        vkCmdUpdateBuffer(cb, state->bounds, 16, sizeof(grids), grids.data());
    }

    void indirect(VkCommandBuffer cb, unsigned index) const {
        vkCmdDispatchIndirect(cb, state->bounds, 16u * (index + 1u));
    }

    void dispatch(VkCommandBuffer cb, unsigned pass, unsigned kernel) const {
        if (!state || pass >= state->count || kernel >= state->pipelines.size())
            throw std::out_of_range("Invalid reverse-region pass or kernel");
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, state->pipelines[kernel]);
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, state->pipelineLayout,
                                0, 1, &state->sets[pass], 0, nullptr);
        if (kernel) {
            indirect(cb, 1);
            return;
        }
        vkCmdDispatch(cb, 1, 1, 1);
        VkMemoryBarrier ready{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        ready.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        ready.dstAccessMask = VK_ACCESS_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             0, 1, &ready, 0, nullptr, 0, nullptr);
    }
};

} // namespace frameflow
