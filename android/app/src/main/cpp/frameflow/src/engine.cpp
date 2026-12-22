// Adapted from the Android compute path in XStreaming, PR #363.
// See NOTICE.md for provenance and third-party requirements.
#include <frameflow/engine.hpp>
#include "resources.hpp"
#ifdef FRAMEFLOW_LOCAL_REVERSE
#include "reverse_region.hpp"
#endif
#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>

namespace frameflow {
namespace {
using Extent = VkExtent2D;

void check(const char *operation, VkResult result) {
    if (result != VK_SUCCESS) throw std::runtime_error(std::string(operation) + " (VkResult " + std::to_string(result) + ")");
}

Extent ceilDiv(Extent input, unsigned divisor) {
    return {(input.width + divisor - 1) / divisor, (input.height + divisor - 1) / divisor};
}

constexpr auto general = VK_IMAGE_LAYOUT_GENERAL;
constexpr auto compute = VK_PIPELINE_BIND_POINT_COMPUTE;
constexpr auto rgba = VK_FORMAT_R8G8B8A8_UNORM;
constexpr auto color = VK_IMAGE_ASPECT_COLOR_BIT;
constexpr auto storage = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
constexpr auto sampled = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
constexpr auto uniform = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
constexpr auto sampler = VK_DESCRIPTOR_TYPE_SAMPLER;
constexpr auto cs = VK_SHADER_STAGE_COMPUTE_BIT;

// Layout of the DLL's constant buffer and push constants.
struct Parameters {
    float fraction;
    uint32_t sequence, hdr, reserved;
    float inverseScale, strength;
};
static_assert(sizeof(Parameters) == 24);
struct Level { uint32_t first, index; };

struct Texture {
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
    unsigned layers{};
};
} // namespace

struct Engine::Impl {
    Device vk;
    VkCommandPool commandPool{};
    VkDevice device;
    Config config;
    std::vector<VkImage> outputs;
    std::array<VkImageView, 3> views{};
    std::array<VkCommandBuffer, 3> recordings{};
    unsigned pending = 0;
    bool failed = false;
    VkPhysicalDeviceMemoryProperties memory{};
    std::array<VkSampler, 3> samplers{};
    VkDescriptorPool pool{};
    VkDescriptorSetLayout layout{};
    std::array<VkDescriptorSet, 3> sets{};
    VkPipelineLayout pipelineLayout{};
    VkBuffer params{};
    // Direct outputs have immutable, per-phase descriptor sets. A nonzero
    // stride gives each phase its own uniform range so only pass 0 needs to
    // record the dynamic input and interpolation times.
    VkDeviceSize phaseStride = 0;
    std::array<bool, 3> recorded{};
    VkDeviceMemory constants{};
    std::array<VkPipeline, 27> shaders{}; // Last slot reserved for our optional post-pass.
    std::array<VkCommandBuffer, 3> commands{};
    std::array<VkFence, 3> fences{};
    std::vector<Texture> textures;
    std::array<std::vector<VkDescriptorImageInfo>, 56> bindings;
    std::array<Extent, 7> pyramid{};

#ifdef FRAMEFLOW_LOCAL_REVERSE
    std::unique_ptr<Impl> reverse;
    ReverseRegion region;
    const ReverseRegion* window = nullptr;
    ReverseRegion::Grids grids{};
#endif
    uint32_t sequence = 0;
    Extent full{}, flow{};
    bool initialized = false;

    Impl(Device context, Config c, const std::vector<VkImage>& targets)
        : vk(context), device(context.device), config(c), outputs(targets), full(c.extent) {
        vkGetPhysicalDeviceMemoryProperties(vk.physical, &memory);
        flow = {uint32_t(full.width / c.inverseScale), uint32_t(full.height / c.inverseScale)};
    }

    ~Impl() {
        if (pending) vkWaitForFences(device, pending, fences.data(), VK_TRUE, UINT64_MAX);
        vkDestroyCommandPool(device, commandPool, nullptr);
        for (auto f : fences) if (f) vkDestroyFence(device, f, nullptr);
        for (auto view : views) if (view) vkDestroyImageView(device, view, nullptr);
        for (auto p : shaders) if (p) vkDestroyPipeline(device, p, nullptr);
        vkDestroyDescriptorPool(device, pool, nullptr);
        vkDestroyPipelineLayout(device, pipelineLayout, nullptr);
        vkDestroyDescriptorSetLayout(device, layout, nullptr);
        for (auto s : samplers) vkDestroySampler(device, s, nullptr);
        vkDestroyBuffer(device, params, nullptr);
        vkFreeMemory(device, constants, nullptr);
        for (const Texture &t : textures) {
            vkDestroyImageView(device, t.view, nullptr);
            vkDestroyImage(device, t.image, nullptr);
            vkFreeMemory(device, t.memory, nullptr);
        }
    }

    void allocate(VkMemoryRequirements req, VkDeviceMemory &out) {
        for (uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
            if (!(req.memoryTypeBits & (1u << i)) ||
                !(memory.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) continue;
            VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            info.allocationSize = req.size;
            info.memoryTypeIndex = i;
            check("vkAllocateMemory", vkAllocateMemory(device, &info, nullptr, &out));
            return;
        }
        throw std::runtime_error("No device-local memory");
    }

    // A feature is written on the odd binding and sampled on the adjacent
    // even binding. A single-layer feature may still be a texture array.
    void texture(unsigned binding, Extent size, unsigned layers, VkFormat format = rgba, bool writablePair = false) {
        Texture &t = textures.emplace_back();
        t.layers = layers;
        VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        image.imageType = VK_IMAGE_TYPE_2D;
        image.extent = {size.width, size.height, 1};
        image.format = format;
        image.mipLevels = 1;
        image.arrayLayers = layers;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (binding != 4 || writablePair) image.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
        if (binding == 55) image.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        check("vkCreateImage", vkCreateImage(device, &image, nullptr, &t.image));
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(device, t.image, &req);
        allocate(req, t.memory);
        check("vkBindImageMemory", vkBindImageMemory(device, t.image, t.memory, 0));
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = t.image;
        view.format = format;
        const bool array = binding == 4 || (format == rgba && binding != 55);
        view.viewType = array ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
        view.subresourceRange = {color, 0, 1, 0, layers};
        check("vkCreateImageView", vkCreateImageView(device, &view, nullptr, &t.view));
        VkDescriptorImageInfo info{VK_NULL_HANDLE, t.view, general};
        bindings[binding].push_back(info);
        if (binding > 4 && binding < 55) bindings[binding + 1].push_back(info);
    }

    void makeFeatures(bool performance, bool writablePair = false) {
        const unsigned channels = performance ? 1 : 2;
        texture(4, full, 2, rgba, writablePair);
        // Seven-scale luminance pyramid. Features are indexed coarse to fine.
        for (unsigned i = 0; i < 7; ++i) {
            Extent mip{flow.width >> i, flow.height >> i};
            texture(5, mip, 1, VK_FORMAT_R8_UNORM);
            const auto quarter = ceilDiv(mip, 4);
            pyramid[6 - i] = quarter;
        }
        for (unsigned i = 0; i < 7; ++i) {
            Extent mip{flow.width >> (6 - i), flow.height >> (6 - i)};
            texture(7, ceilDiv(mip, 2), channels);
            texture(9, ceilDiv(mip, 2), channels);
            texture(11, pyramid[i], 2 * channels);
            texture(13, pyramid[i], 6 * channels);
        }
        for (unsigned b = 15; b <= 21; b += 2) texture(b, pyramid[6], 2);
        for (unsigned i = 0; i < 6; ++i)
            texture(23, {flow.width >> (2 + i), flow.height >> (2 + i)}, 1, VK_FORMAT_R8_UNORM);
        // Each refinement network has four intermediate tensors and a
        // floating-point motion field. Only the finest three need all passes.
        for (unsigned i = 0; i < 7; ++i) {
            for (unsigned base : {25u, 35u, 45u}) {
                if (i < 4 && base != 25) continue;
                for (unsigned k = 0; k < 4; ++k) {
                    unsigned depth = base == 45 ? channels : (k == 0 ? 3 : 2 * channels);
                    texture(base + 2 * k, pyramid[i], depth);
                }
                texture(base + 8, pyramid[i], 1, VK_FORMAT_R16G16B16A16_SFLOAT);
            }
        }

        if (!config.directOutput) {
            texture(55, full, 1);
            return;
        }
        // Binding 55 is write-only. Use one immutable set per prediction so
        // queued passes never race with a descriptor update on the CPU.
        for (size_t i = 0; i < outputs.size(); ++i) {
            VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            view.image = outputs[i];
            view.format = rgba;
            view.viewType = VK_IMAGE_VIEW_TYPE_2D;
            view.subresourceRange = {color, 0, 1, 0, 1};
            check("output image view", vkCreateImageView(device, &view, nullptr, &views[i]));
        }
        bindings[55].push_back({VK_NULL_HANDLE, views[0], general});
    }

    void makeSet() {
        VkBufferCreateInfo buf{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        buf.size = sizeof(Parameters);
        if (config.directOutput && config.reuseCommands && !config.staticGuard && outputs.size() > 1) {
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(vk.physical, &props);
            const auto alignment = props.limits.minUniformBufferOffsetAlignment;
            phaseStride = (sizeof(Parameters) + alignment - 1) / alignment * alignment;
            buf.size = phaseStride * outputs.size();
        }
        buf.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
#ifdef FRAMEFLOW_LOCAL_REVERSE
        if (config.staticGuard) {
            buf.size += sizeof(Parameters);
            buf.usage |= VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        }
#endif
        check("vkCreateBuffer", vkCreateBuffer(device, &buf, nullptr, &params));
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device, params, &req);
        allocate(req, constants);
        check("vkBindBufferMemory", vkBindBufferMemory(device, params, constants, 0));

        for (unsigned i = 0; i < 3; ++i) {
            VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            info.magFilter = info.minFilter = VK_FILTER_LINEAR;
            info.addressModeU = info.addressModeV = info.addressModeW = i == 2
                    ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
            info.borderColor = i == 1 ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE
                                      : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
            check("vkCreateSampler", vkCreateSampler(device, &info, nullptr, &samplers[i]));
            bindings[i + 1].push_back({samplers[i], VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED});
        }

        std::vector<VkDescriptorSetLayoutBinding> slots;
        slots.push_back({0, uniform, 1, cs, nullptr});
        for (unsigned i = 1; i < bindings.size(); ++i) {
            auto type = i < 4 ? sampler : (i % 2 ? storage : sampled);
            slots.push_back({i, type, uint32_t(bindings[i].size()), cs, nullptr});
        }
        VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        sl.bindingCount = slots.size();
        sl.pBindings = slots.data();
        check("vkCreateDescriptorSetLayout", vkCreateDescriptorSetLayout(device, &sl, nullptr, &layout));

        const auto n = config.directOutput ? uint32_t(outputs.size()) : 1u;
        const VkDescriptorPoolSize sizes[]{{uniform, n}, {sampler, 3*n}, {sampled, 111*n}, {storage, 111*n}};
        VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pi.maxSets = n;
        pi.poolSizeCount = 4;
        pi.pPoolSizes = sizes;
        check("vkCreateDescriptorPool", vkCreateDescriptorPool(device, &pi, nullptr, &pool));
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = pool;
        ai.descriptorSetCount = n;

        std::array<VkDescriptorSetLayout, 3> layouts{layout, layout, layout};
        ai.pSetLayouts = layouts.data();
        check("vkAllocateDescriptorSets", vkAllocateDescriptorSets(device, &ai, sets.data()));
        VkDescriptorBufferInfo bi{params, 0, sizeof(Parameters)};
        for (unsigned i = 0; i < n; ++i) {
            bi.offset = i * phaseStride;
            if (config.directOutput) bindings[55][0].imageView = views[i];
            for (const auto &slot : slots) {
                VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                write.dstSet = sets[i];
                write.dstBinding = slot.binding;
                write.descriptorType = slot.descriptorType;
                write.descriptorCount = slot.descriptorCount;
                if (slot.binding == 0) write.pBufferInfo = &bi;
                else write.pImageInfo = bindings[slot.binding].data();
                vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
            }
        }
        VkPushConstantRange range{cs, 0, sizeof(Level)};
        VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        li.setLayoutCount = 1;
        li.pSetLayouts = &layout;
        li.pushConstantRangeCount = 1;
        li.pPushConstantRanges = &range;
        check("vkCreatePipelineLayout", vkCreatePipelineLayout(device, &li, nullptr, &pipelineLayout));
    }

    double originalUs = 0, tiledUs = 0;

    VkPipeline tiledPipeline() {
        static constexpr uint32_t compact[] =
#include "mip16.inc"
        ;
        return createPipeline(0, compact, std::size(compact));
    }

    void load(const std::array<std::vector<uint32_t>, 26>& resources) {
        for (unsigned i = 0; i < resources.size(); ++i) {
            if (i == 0 && config.tiled)
                shaders[i] = tiledPipeline();
            else shaders[i] = createPipeline(i, resources[i].data(), resources[i].size());
        }
#ifdef FRAMEFLOW_STATIC_GUARD
        if (config.staticGuard) {
            static constexpr uint32_t guard[] =
#include "static_guard.inc"
            ;
            static constexpr uint32_t light[] =
#include "light_guard.inc"
            ;
            if (config.lightGuard)
                shaders[26] = createPipeline(26, light, sizeof(light) / sizeof(uint32_t));
            else
                shaders[26] = createPipeline(26, guard, sizeof(guard) / sizeof(uint32_t));
        }
#endif
    }

    VkPipeline createPipeline(unsigned i, const uint32_t* code, size_t words) {
        VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        sm.pCode = code;
        sm.codeSize = words * sizeof(uint32_t);
        VkShaderModule module{};
        check("vkCreateShaderModule", vkCreateShaderModule(device, &sm, nullptr, &module));
        VkComputePipelineCreateInfo pi{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        pi.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        pi.stage.stage = cs;
        pi.stage.module = module;
        pi.stage.pName = "main";
        pi.layout = pipelineLayout;
        VkPipeline pipeline{};
        auto result = vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &pi, nullptr, &pipeline);
        vkDestroyShaderModule(device, module, nullptr);
        if (result != VK_SUCCESS) {

            throw std::runtime_error("Pipeline stage " + std::to_string(i)
                + (config.fp16 ? " FP16" : " FP32") + " (VkResult " + std::to_string(result) + ")");
        }
        return pipeline;
    }

    void barrier(VkCommandBuffer cb) {
        VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                0, 1, &b, 0, nullptr, 0, nullptr);
    }

    void prepareImages(VkCommandBuffer cb) {
        std::vector<VkImageMemoryBarrier> init;
        for (const auto &t : textures) {
            VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            b.newLayout = general;
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            b.image = t.image;
            b.subresourceRange = {color, 0, 1, 0, t.layers};
            init.push_back(b);
        }
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                0, 0, nullptr, 0, nullptr, init.size(), init.data());
        const VkClearColorValue zero{};
        for (auto &b : init) vkCmdClearColorImage(cb, b.image, general, &zero, 1, &b.subresourceRange);
        barrier(cb);
    }

    // All images belong to the same queue family and use GENERAL layout.
    void copy(VkCommandBuffer cb, VkImage src, VkImage dst, unsigned layer) {
        VkImageCopy region{};
        region.srcSubresource = {color, 0, 0, 1};
        region.dstSubresource = {color, 0, layer, 1};
        region.extent = {full.width, full.height, 1};
        vkCmdCopyImage(cb, src, general, dst, general, 1, &region);
    }

    // Kernel indices relative to the selected precision/model family.
    enum Kernel : unsigned {
        Mipmaps = 0, Generate = 1, Gamma = 2, Delta = 7, Alpha = 12, Epsilon = 16, Beta = 21
    };

    void dispatch(VkCommandBuffer cb, unsigned shader, Extent extent,
                  unsigned level = 0, bool first = false) {
        const unsigned group = shader == Mipmaps ? 64 : shader == Generate ? 16
                               : shader == Beta + 4 ? 32 : 8;
        const auto grid = ceilDiv(extent, group);
        const Level pc{first ? 1u : 0u, level};
        vkCmdBindPipeline(cb, compute, shaders[shader]);
        vkCmdPushConstants(cb, pipelineLayout, cs, 0, sizeof(pc), &pc);
        launch(cb, grid);
    }

    void launch(VkCommandBuffer cb, Extent grid) {
#ifdef FRAMEFLOW_LOCAL_REVERSE
        if (window) {
            for (unsigned i = 0; i < grids.size(); ++i) {
                if (grids[i][0] != grid.width || grids[i][1] != grid.height) continue;
                window->indirect(cb, i);
                return;
            }
            throw std::logic_error("Missing reverse dispatch size");
        }
#endif
        vkCmdDispatch(cb, grid.width, grid.height, 1);
    }

    // Extract once per input, then estimate motion coarse to fine for each
    // interpolation time. Only the last three levels need extra refinement.
    void extract(VkCommandBuffer cb) {
        dispatch(cb, Mipmaps, flow);
        barrier(cb);
        // Within an Alpha layer all seven scales are independent.
        for (unsigned k = 0; k < 4; ++k) {
            for (unsigned i = 0; i < 7; ++i) {
                Extent mip{flow.width >> (6 - i), flow.height >> (6 - i)};
                dispatch(cb, Alpha + k, k < 2 ? ceilDiv(mip, 2) : pyramid[i], i);
            }
            barrier(cb);
        }
        for (unsigned k = 0; k < 5; ++k) {
            dispatch(cb, Beta + k, pyramid.back());
            barrier(cb);
        }
    }

    void refine(VkCommandBuffer cb, Kernel network, unsigned level, Extent size) {
        for (unsigned k = 0; k < 5; ++k) {
            dispatch(cb, network + k, size, level, level == 0 && (k == 0 || k == 4));
            barrier(cb);
        }
    }

    void interpolate(VkCommandBuffer cb) {
        for (unsigned i = 0; i < 7; ++i) {
            refine(cb, Gamma, i, pyramid[i]);
            if (i < 4) continue;
            refine(cb, Delta, i - 4, pyramid[i]);
            refine(cb, Epsilon, i - 4, pyramid[i]);
        }
        dispatch(cb, Generate, full);
        barrier(cb);
    }

#ifdef FRAMEFLOW_LOCAL_REVERSE
    // Fixed compute budget, moving window. Keep a halo around the useful
    // interior for network context. On very small inputs skip the second pass.
    void makeReverse(const std::array<std::vector<uint32_t>, 26>& kernels) {
        Config c = config;
        const auto align = [](uint32_t n) { return (n + 63u) & ~63u; };
        // A 3x or 4x sequence pays for a reverse pass for every generated
        // phase. Limit its field of view, retaining full pixel density.
        const bool multi = outputs.size() > 1 && full.height >= 1080;
        c.extent = multi ? Extent{align(3 * full.width / 10), align(8 * full.height / 15)}
                         : Extent{align(3 * full.width / 8), align(2 * full.height / 3)};
        if (c.extent.width < 128 * c.inverseScale || c.extent.height < 128 * c.inverseScale ||
            c.extent.width >= full.width || c.extent.height >= full.height) return;
        c.directOutput = c.reuseCommands = false;
        c.externalBarrier = nullptr;
        c.user = nullptr;
        reverse = std::make_unique<Impl>(vk, c, std::vector<VkImage>{});
        auto& r = *reverse;
        r.window = &region;
        r.makeFeatures(c.performance, true);
        // All distinct grid shapes needed by the reverse model. The GPU
        // enables or zeroes X on each pair. Reuse the same grid at every phase.
        auto grid = [&](unsigned slot, Extent size, unsigned group) {
            auto n = ceilDiv(size, group);
            r.grids[slot] = {n.width, n.height, 1, n.width};
        };
        grid(0, r.flow, 64);
        grid(1, r.full, 16);
        grid(2, r.pyramid.back(), 32);
        for (unsigned i = 0; i < 7; ++i) {
            Extent mip{r.flow.width >> (6 - i), r.flow.height >> (6 - i)};
            grid(3 + i, ceilDiv(mip, 2), 8);
            grid(10 + i, r.pyramid[i], 8);
        }
        r.makeSet();
        r.load(kernels);
        std::vector<VkImageView> targets;
        if (config.directOutput) targets.assign(views.begin(), views.begin() + outputs.size());
        else targets.push_back(textures.back().view);
        region.init(vk.physical, device, params, samplers[2], textures.front().view,
                    bindings[34].back().imageView, bindings[44].back().imageView,
                    bindings[54].back().imageView, r.textures.front().view, r.textures.back().view,
                    r.bindings[34].back().imageView, r.bindings[44].back().imageView,
                    r.bindings[54].back().imageView, targets);
    }

    void reversePass(VkCommandBuffer cb, unsigned pass) {
        auto& r = *reverse;
        auto target = config.directOutput ? pass : 0u;
        if (pass == 0) {
            region.dispatch(cb, target, 0);
            region.dispatch(cb, target, 1);
            barrier(cb);
            // Current is slot zero. Restart every pair at sequence zero so
            // an earlier window never becomes the third history feature.
            const Parameters seed{.5f, 0, 0, 0, config.inverseScale, .5f};
            vkCmdUpdateBuffer(cb, r.params, 0, sizeof(seed), &seed);
            barrier(cb);
            r.recordCompute(cb, 0, true);
        }
        // Set the reversed phase from a transfer buffer populated by run().
        // Reusable command buffers are shared by different requested factors.
        VkBufferCopy copyParams{sizeof(Parameters), 0, sizeof(Parameters)};
        vkCmdCopyBuffer(cb, params, r.params, 1, &copyParams);
        barrier(cb);
        r.recordCompute(cb, pass, false);
        region.dispatch(cb, target, 2);
        barrier(cb);
    }
#endif

    void recordCompute(VkCommandBuffer cb, unsigned pass, bool historyOnly) {
        const auto set = sets[config.directOutput ? pass : 0];
        vkCmdBindDescriptorSets(cb, compute, pipelineLayout, 0, 1, &set, 0, nullptr);
        if (pass == 0) extract(cb);
        if (historyOnly) return;
        interpolate(cb);
        if (config.staticGuard) {
            const auto grid = ceilDiv(full, 16);
            vkCmdBindPipeline(cb, compute, shaders[26]);
            launch(cb, grid);
            barrier(cb);
#ifdef FRAMEFLOW_LOCAL_REVERSE
            if (reverse) reversePass(cb, pass);
#endif
        }
    }

    // Benchmark the same first pass as extract(), before recording any reusable
    // commands. Only private history and mip levels are touched. No camera,
    // decoder or presentation image is acquired, and sequence stays at zero.
    void probePyramid(unsigned bits, double period) {
        if (!bits || bits > 64 || !(period > 0)) return;
        struct Trial {
            VkDevice device;
            VkQueryPool queries{};
            VkPipeline tiled{};
            ~Trial() {
                if (queries) vkDestroyQueryPool(device, queries, nullptr);
                if (tiled) vkDestroyPipeline(device, tiled, nullptr);
            }
        } trial{device};

        // Discard the first pair and alternate the order to reduce clock bias.
        constexpr bool order[] = {false, true, true, false, false, true, true, false};
        constexpr unsigned count = 2 * std::size(order);
        VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qi.queryCount = count;
        if (vkCreateQueryPool(device, &qi, nullptr, &trial.queries) != VK_SUCCESS) return;
        try {
            trial.tiled = tiledPipeline();
        } catch (const std::runtime_error&) {
            // An optional pipeline must not prevent using the original.
            return;
        }

        const auto cb = commands[0];
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check("begin pyramid probe", vkBeginCommandBuffer(cb, &begin));
        vkCmdResetQueryPool(cb, trial.queries, 0, count);
        prepareImages(cb);
        const Parameters data{0.5f, 0, 0, 0, config.inverseScale, 0.5f};
        vkCmdUpdateBuffer(cb, params, 0, sizeof(data), &data);
        vkCmdBindDescriptorSets(cb, compute, pipelineLayout, 0, 1, sets.data(), 0, nullptr);
        const Level pc{};
        vkCmdPushConstants(cb, pipelineLayout, cs, 0, sizeof(pc), &pc);
        const auto grid = ceilDiv(flow, 64);
        unsigned query = 0;
        for (bool useTile : order) {
            barrier(cb);
            vkCmdBindPipeline(cb, compute, useTile ? trial.tiled : shaders[Mipmaps]);
            vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, trial.queries, query++);
            vkCmdDispatch(cb, std::min(grid.width, 12u), std::min(grid.height, 8u), 1);
            vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, trial.queries, query++);
        }
        check("end pyramid probe", vkEndCommandBuffer(cb));
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cb;
        check("submit pyramid probe", vkQueueSubmit(vk.queue, 1, &submit, fences[0]));
        check("wait pyramid probe", vkWaitForFences(device, 1, fences.data(), VK_TRUE, UINT64_MAX));

        uint64_t stamps[count]{};
        if (vkGetQueryPoolResults(device, trial.queries, 0, count, sizeof(stamps), stamps,
                                  sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return;
        const auto mask = UINT64_MAX >> (64 - bits);
        std::array<uint64_t, 3> times[2]{};
        for (unsigned i = 2; i < std::size(order); ++i) {
            const auto ticks = (stamps[2*i+1] - stamps[2*i]) & mask;
            if (!ticks) return;
            times[order[i]][i/2 - 1] = ticks;
        }
        for (auto& values : times) std::sort(values.begin(), values.end());
        originalUs = times[0][1] * period / 1000.;
        tiledUs = times[1][1] * period / 1000.;
        if (tiledUs < originalUs * 0.85) {
            std::swap(shaders[Mipmaps], trial.tiled);
            config.tiled = true;
        }
    }

    void allocateCommands() {
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.queueFamilyIndex = vk.family;
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        check("vkCreateCommandPool", vkCreateCommandPool(device, &poolInfo, nullptr, &commandPool));

        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool = commandPool;
        alloc.commandBufferCount = static_cast<uint32_t>(outputs.size());
        alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        check("primary buffers", vkAllocateCommandBuffers(device, &alloc, commands.data()));
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        for (size_t i = 0; i < outputs.size(); ++i)
            check("vkCreateFence", vkCreateFence(device, &fi, nullptr, &fences[i]));
        if (!config.reuseCommands) return;
        alloc.level = VK_COMMAND_BUFFER_LEVEL_SECONDARY;
        check("secondary buffers", vkAllocateCommandBuffers(device, &alloc, recordings.data()));
    }

    void prepareCommands() {
        if (!config.reuseCommands) return;
        VkCommandBufferInheritanceInfo inheritance{VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO};
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.pInheritanceInfo = &inheritance;
        for (unsigned i = 0; i < outputs.size(); ++i) {
            check("begin reusable pass", vkBeginCommandBuffer(recordings[i], &begin));
            recordCompute(recordings[i], i, false);
            check("end reusable pass", vkEndCommandBuffer(recordings[i]));
        }
    }

    // Cover producer/consumer commands outside the engine on the same queue.
    static void boundary(VkCommandBuffer cb) {
        VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                             VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &b, 0, nullptr, 0, nullptr);
    }

    void external(VkCommandBuffer cb, VkImage image, bool acquire, bool isInput) {
        if (config.externalBarrier) config.externalBarrier(cb, image, acquire, isInput, config.user);
    }

    void run(VkImage current, unsigned factor) {
        const bool historyOnly = factor == 1;
        const unsigned passes = historyOnly ? 1 : factor - 1;
        // The previous final fence retires the entire pair. Keep separate
        // completion signals so the presenter can consume the first phase early.
        check("vkResetFences", vkResetFences(device, passes, fences.data()));
        for (unsigned i = 0; i < passes; ++i) {
            const auto cb = commands[i];
            if (!recorded[i]) recordPass(cb, current, factor, i, historyOnly);
            VkSubmitInfo submitInfo{VK_STRUCTURE_TYPE_SUBMIT_INFO};
            submitInfo.commandBufferCount = 1;
            submitInfo.pCommandBuffers = &cb;
            check("vkQueueSubmit", vkQueueSubmit(vk.queue, 1, &submitInfo, fences[i]));
            ++pending;
            initialized = true;
        }
        ++sequence;
    }

    void recordPass(VkCommandBuffer cb, VkImage current, unsigned factor, unsigned i, bool historyOnly) {
        const bool cache = phaseStride && i > 0;
        // RESET_COMMAND_BUFFER_BIT makes begin reset an executable buffer.
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = cache ? 0 : VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check("vkBeginCommandBuffer", vkBeginCommandBuffer(cb, &begin));
        if (!initialized) {
            prepareImages(cb);
#ifdef FRAMEFLOW_LOCAL_REVERSE
            if (reverse) {
                reverse->prepareImages(cb);
                region.prepare(cb, reverse->grids);
                barrier(cb);
            }
#endif
        }
        if (i == 0) {
            boundary(cb);
            external(cb, current, true, true);
            copy(cb, current, textures.front().image, sequence % 2);
            external(cb, current, false, true);
        }
        const Parameters data{historyOnly ? 0.5f : float(i + 1) / float(factor),
                              sequence, 0, 0, config.inverseScale, 0.5f};
        if (!cache) {
            vkCmdUpdateBuffer(cb, params, 0, sizeof(data), &data);
            if (phaseStride) {
                for (unsigned j = 1; j + 1 < factor; ++j) {
                    Parameters phase = data;
                    phase.fraction = float(j + 1) / float(factor);
                    vkCmdUpdateBuffer(cb, params, j * phaseStride, sizeof(phase), &phase);
                }
            }
        }
#ifdef FRAMEFLOW_LOCAL_REVERSE
        if (reverse && !historyOnly) {
            const Parameters rev{float(factor - 1 - i) / float(factor), 1, 0, 0,
                                 config.inverseScale, .5f};
            vkCmdUpdateBuffer(cb, params, sizeof(data), sizeof(rev), &rev);
        }
#endif
        barrier(cb);
        if (!historyOnly) external(cb, outputs[i], true, false);
        if (config.reuseCommands && !historyOnly)
            vkCmdExecuteCommands(cb, 1, &recordings[i]);
        else
            recordCompute(cb, i, historyOnly);
        if (!historyOnly && !config.directOutput)
            copy(cb, textures.back().image, outputs[i], 0);
        if (!historyOnly) external(cb, outputs[i], false, false);
        // A cached phase may be the final pass at 3x but intermediate at 4x.
        boundary(cb);
        check("vkEndCommandBuffer", vkEndCommandBuffer(cb));
        recorded[i] = cache;
    }
};

Engine::Engine() = default;
Engine::~Engine() = default;

PyramidResult Engine::init(Device device, Config config, const std::vector<uint8_t>& dll,
                  const std::vector<VkImage>& outputs) {
    if (impl_) throw std::logic_error("Create a new engine to reconfigure it");
    if (!device.physical || !device.device || !device.queue || outputs.empty() || outputs.size() > 3)
        throw std::invalid_argument("Expected a Vulkan device, compute queue and 1-3 output images");
    for (auto image : outputs)
        if (!image || std::count(outputs.begin(), outputs.end(), image) != 1)
            throw std::invalid_argument("Each output needs a distinct non-null VkImage");
#ifndef FRAMEFLOW_STATIC_GUARD
    if (config.staticGuard) throw std::invalid_argument("Build with FRAMEFLOW_STATIC_GUARD=ON");
#endif
    const auto scale = config.inverseScale;
    if (!(scale >= 1.f && scale <= 4.f && config.extent.width >= scale * 128 &&
          config.extent.height >= scale * 128))
        throw std::invalid_argument("Expected inverseScale in [1,4] and flow size >= 128x128");

    const auto shaders = detail::loadShaders(dll, config.fp16, config.performance);
    uint32_t familyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(device.physical, &familyCount, nullptr);
    if (device.family >= familyCount) throw std::invalid_argument("Invalid queue family");
    std::vector<VkQueueFamilyProperties> families(familyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(device.physical, &familyCount, families.data());
    if (!(families[device.family].queueFlags & VK_QUEUE_COMPUTE_BIT))
        throw std::invalid_argument("Queue family lacks compute support");
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(device.physical, &props);
    const auto& limits = props.limits;
    if (props.apiVersion < VK_API_VERSION_1_1) throw std::runtime_error("Vulkan 1.1 required");
    if (config.extent.width > limits.maxImageDimension2D || config.extent.height > limits.maxImageDimension2D)
        throw std::invalid_argument("Frame exceeds maxImageDimension2D");
    if (limits.maxComputeWorkGroupInvocations < 1024 ||
        limits.maxComputeWorkGroupSize[0] < 32 || limits.maxComputeWorkGroupSize[1] < 32)
        throw std::runtime_error("Mipmaps and Beta require 32x32 workgroups (1024 invocations)");
    if (limits.maxPerStageDescriptorSampledImages < 111 || limits.maxDescriptorSetSampledImages < 111 ||
        limits.maxPerStageDescriptorStorageImages < 111 || limits.maxDescriptorSetStorageImages < 111 ||
        limits.maxPerStageResources < 226)
        throw std::runtime_error("Need 111 sampled images, 111 storage images and 226 resources per stage");
    VkPhysicalDeviceShaderFloat16Int8Features half{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES};
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    // On 1.1 FP16 is optional. Never chain an unsupported feature
    // structure into the baseline FP32 query. The host owns device creation.
    if (config.fp16) {
        if (props.apiVersion < VK_API_VERSION_1_2) {
            uint32_t count = 0;
            check("Count Vulkan extensions",
                  vkEnumerateDeviceExtensionProperties(device.physical, nullptr, &count, nullptr));
            std::vector<VkExtensionProperties> extensions(count);
            check("List Vulkan extensions",
                  vkEnumerateDeviceExtensionProperties(device.physical, nullptr, &count, extensions.data()));
            if (std::none_of(extensions.begin(), extensions.end(), [](const auto& ext) {
                    return std::strcmp(ext.extensionName, VK_KHR_SHADER_FLOAT16_INT8_EXTENSION_NAME) == 0;
                }))
                throw std::runtime_error("FP16 requires VK_KHR_shader_float16_int8 on Vulkan 1.1");
        }
        features.pNext = &half;
    }
    vkGetPhysicalDeviceFeatures2(device.physical, &features);
    if (!features.features.shaderStorageImageExtendedFormats)
        throw std::runtime_error("Missing shaderStorageImageExtendedFormats");
    if (config.fp16 && !half.shaderFloat16) throw std::runtime_error("Missing shaderFloat16");

    auto s = std::make_unique<Impl>(device, config, outputs);
    s->makeFeatures(config.performance);
    s->makeSet();
    s->load(shaders);
    s->allocateCommands();
    if (config.autoPyramid && !config.tiled)
        s->probePyramid(families[device.family].timestampValidBits, limits.timestampPeriod);
#ifdef FRAMEFLOW_LOCAL_REVERSE
    if (config.staticGuard && !config.lightGuard) s->makeReverse(shaders);
#endif
    s->prepareCommands();
    impl_ = std::move(s);
    return {impl_->config.tiled, impl_->originalUs, impl_->tiledUs};
}

void Engine::submit(VkImage current, unsigned factor) {
    if (!impl_ || impl_->failed) throw std::logic_error("No usable engine");
    auto& s = *impl_;
    if (s.pending) throw std::logic_error("Wait for the final pass before reusing this engine");
    if (!current || std::count(s.outputs.begin(), s.outputs.end(), current))
        throw std::invalid_argument("Expected a non-null input distinct from outputs");
    if (!factor || factor > s.outputs.size() + 1)
        throw std::invalid_argument("Factor exceeds output capacity or is zero");
    try {
        s.run(current, factor);
    } catch (...) {
        s.failed = true;
        throw;
    }
}

void Engine::wait(unsigned pass) {
    if (!impl_ || pass >= impl_->pending) throw std::out_of_range("No such pending pass");
    auto& s = *impl_;
    check("vkWaitForFences", vkWaitForFences(s.device, 1, &s.fences[pass], VK_TRUE, 4000000000ULL));
    if (pass + 1 == s.pending) s.pending = 0;
}

} // namespace frameflow
