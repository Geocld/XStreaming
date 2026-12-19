// Android implementation of the resource interface in the Steam lsfg-vk DLL.
// The stage names follow the MIT framegen renderer. No desktop runtime, shader
// blobs, external semaphore handles or second Vulkan device are needed.
#include "vulkan_dll.hpp"
#include "init_error.hpp"
#include "android_vk_session.hpp"
#include <android/log.h>
#include <pe-parse/parse.h>
#include <array>
#include <cstring>
#include <string>
#include <utility>
#include <stdexcept>
#include <unordered_map>

namespace lsfg_android {
namespace {
using ShaderMap = std::unordered_map<unsigned, std::vector<uint32_t>>;
using Extent = VkExtent2D;

int collect(void *opaque, const peparse::resource &res) {
    if (res.type != peparse::RT_RCDATA || !res.buf) return 0;
    const size_t size = res.buf->bufLen;
    if (size < 20 || size > 1024 * 1024 || size % 4) return 0;
    std::vector<uint32_t> words(size / 4);
    std::memcpy(words.data(), res.buf->buf, size);
    if (words[0] == 0x07230203) {
        // Mipmap generation is the one named resource ("0").
        const unsigned id = res.name <= 98 ? res.name : 0;
        (*static_cast<ShaderMap *>(opaque))[id] = std::move(words);
    }
    return 0;
}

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

struct VulkanDll::Impl {
    VulkanSession &vk;
    const VolkDeviceTable &fn;
    VkDevice device;
    VkPhysicalDeviceMemoryProperties memory{};
    std::array<VkSampler, 3> samplers{};
    VkDescriptorPool pool{};
    VkDescriptorSetLayout layout{};
    VkDescriptorSet set{};
    VkPipelineLayout pipelineLayout{};
    VkBuffer params{};
    VkDeviceMemory constants{};
    std::array<VkPipeline, 26> shaders{};
    std::array<VkCommandBuffer, 3> commands{};
    std::array<VkFence, 3> fences{};
    std::vector<Texture> textures;
    std::array<std::vector<VkDescriptorImageInfo>, 56> bindings;
    std::array<Extent, 7> pyramid{};
    const AhbImage *input = nullptr;
    const AhbImage *output = nullptr;
    unsigned count = 0;
    unsigned sequence = 0;
    float scale = 1;
    Extent full{}, flow{};
    bool initialized = false;

    explicit Impl(VulkanSession &session) : vk(session), fn(session.fn), device(session.device) {
        vkGetPhysicalDeviceMemoryProperties(vk.physicalDevice, &memory);
    }

    ~Impl() {
        if (initialized) fn.vkQueueWaitIdle(vk.computeQueue);
        for (auto f : fences) if (f) fn.vkDestroyFence(device, f, nullptr);
        if (commands[0]) fn.vkFreeCommandBuffers(device, vk.commandPool, count, commands.data());
        for (auto p : shaders) if (p) fn.vkDestroyPipeline(device, p, nullptr);
        fn.vkDestroyDescriptorPool(device, pool, nullptr);
        fn.vkDestroyPipelineLayout(device, pipelineLayout, nullptr);
        fn.vkDestroyDescriptorSetLayout(device, layout, nullptr);
        for (auto s : samplers) fn.vkDestroySampler(device, s, nullptr);
        fn.vkDestroyBuffer(device, params, nullptr);
        fn.vkFreeMemory(device, constants, nullptr);
        for (const Texture &t : textures) {
            fn.vkDestroyImageView(device, t.view, nullptr);
            fn.vkDestroyImage(device, t.image, nullptr);
            fn.vkFreeMemory(device, t.memory, nullptr);
        }
    }

    void allocate(VkMemoryRequirements req, VkDeviceMemory &out) {
        for (uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
            if (!(req.memoryTypeBits & (1u << i)) ||
                !(memory.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) continue;
            VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            info.allocationSize = req.size;
            info.memoryTypeIndex = i;
            check("vkAllocateMemory", fn.vkAllocateMemory(device, &info, nullptr, &out));
            return;
        }
        throw std::runtime_error("No device-local memory");
    }

    // A feature is written on the odd binding and sampled on the adjacent
    // even binding. A single-layer feature may still be a texture array.
    void texture(unsigned binding, Extent size, unsigned layers, VkFormat format = rgba) {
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
        if (binding != 4) image.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
        if (binding == 55) image.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        check("vkCreateImage", fn.vkCreateImage(device, &image, nullptr, &t.image));
        VkMemoryRequirements req;
        fn.vkGetImageMemoryRequirements(device, t.image, &req);
        allocate(req, t.memory);
        check("vkBindImageMemory", fn.vkBindImageMemory(device, t.image, t.memory, 0));
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = t.image;
        view.format = format;
        const bool array = binding == 4 || (format == rgba && binding != 55);
        view.viewType = array ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
        view.subresourceRange = {color, 0, 1, 0, layers};
        check("vkCreateImageView", fn.vkCreateImageView(device, &view, nullptr, &t.view));
        VkDescriptorImageInfo info{VK_NULL_HANDLE, t.view, general};
        bindings[binding].push_back(info);
        if (binding > 4 && binding < 55) bindings[binding + 1].push_back(info);
    }

    void makeFeatures(bool performance) {
        const unsigned channels = performance ? 1 : 2;
        texture(4, full, 2);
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
        texture(55, full, 1);
    }

    void makeSet() {
        VkBufferCreateInfo buf{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        buf.size = sizeof(Parameters);
        buf.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        check("vkCreateBuffer", fn.vkCreateBuffer(device, &buf, nullptr, &params));
        VkMemoryRequirements req;
        fn.vkGetBufferMemoryRequirements(device, params, &req);
        allocate(req, constants);
        check("vkBindBufferMemory", fn.vkBindBufferMemory(device, params, constants, 0));

        for (unsigned i = 0; i < 3; ++i) {
            VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            info.magFilter = info.minFilter = VK_FILTER_LINEAR;
            info.addressModeU = info.addressModeV = info.addressModeW = i == 2
                    ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
            info.borderColor = i == 1 ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE
                                      : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
            check("vkCreateSampler", fn.vkCreateSampler(device, &info, nullptr, &samplers[i]));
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
        check("vkCreateDescriptorSetLayout", fn.vkCreateDescriptorSetLayout(device, &sl, nullptr, &layout));

        const VkDescriptorPoolSize sizes[]{{uniform, 1}, {sampler, 3}, {sampled, 111}, {storage, 111}};
        VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pi.maxSets = 1;
        pi.poolSizeCount = 4;
        pi.pPoolSizes = sizes;
        check("vkCreateDescriptorPool", fn.vkCreateDescriptorPool(device, &pi, nullptr, &pool));
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = pool;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &layout;
        check("vkAllocateDescriptorSets", fn.vkAllocateDescriptorSets(device, &ai, &set));

        VkDescriptorBufferInfo bi{params, 0, sizeof(Parameters)};
        for (const auto &slot : slots) {
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet = set;
            write.dstBinding = slot.binding;
            write.descriptorType = slot.descriptorType;
            write.descriptorCount = slot.descriptorCount;
            if (slot.binding == 0) write.pBufferInfo = &bi;
            else write.pImageInfo = bindings[slot.binding].data();
            fn.vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
        }
        VkPushConstantRange range{cs, 0, sizeof(Level)};
        VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        li.setLayoutCount = 1;
        li.pSetLayouts = &layout;
        li.pushConstantRangeCount = 1;
        li.pPushConstantRanges = &range;
        check("vkCreatePipelineLayout", fn.vkCreatePipelineLayout(device, &li, nullptr, &pipelineLayout));
    }

    void load(const char *path, bool half, bool performance) {
        ShaderMap resources;
        auto *pe = peparse::ParsePEFromFile(path);
        if (!pe) throw std::runtime_error("Unreadable Vulkan data file");
        peparse::IterRsrc(pe, collect, &resources);
        peparse::DestructParsedPE(pe);
        // IDs 0 and 1 are common. Each precision has 24 standard and
        // 24 lightweight kernels in this DLL revision.
        const unsigned start = 3 + (half ? 48 : 0) + (performance ? 24 : 0);
        for (unsigned i = 0; i < shaders.size(); ++i) {
            const auto id = i < 2 ? i : start + i - 2;
            if (!resources.count(id)) throw std::runtime_error("Missing shader " + std::to_string(id));
            const auto &words = resources.at(id);
            VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            sm.pCode = words.data();
            sm.codeSize = words.size() * sizeof(uint32_t);
            VkShaderModule module{};
            check("vkCreateShaderModule", fn.vkCreateShaderModule(device, &sm, nullptr, &module));
            VkComputePipelineCreateInfo pi{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
            pi.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            pi.stage.stage = cs;
            pi.stage.module = module;
            pi.stage.pName = "main";
            pi.layout = pipelineLayout;
            auto result = fn.vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &pi, nullptr, &shaders[i]);
            fn.vkDestroyShaderModule(device, module, nullptr);
            if (result != VK_SUCCESS) {
                initFailed("vkCreateComputePipelines shader %u FP%d (VkResult %d)", id, half ? 16 : 32, int(result));
                check("vkCreateComputePipelines", result);
            }
        }
    }

    void barrier(VkCommandBuffer cb) {
        VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        fn.vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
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
        fn.vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                0, 0, nullptr, 0, nullptr, init.size(), init.data());
        const VkClearColorValue zero{};
        for (auto &b : init) fn.vkCmdClearColorImage(cb, b.image, general, &zero, 1, &b.subresourceRange);
        barrier(cb);
    }

    // The render loop keeps AHB images in GENERAL and releases them to
    // EXTERNAL. Transfer ownership only for the duration of the device copy.
    void copy(VkCommandBuffer cb, VkImage ahb, bool read, unsigned layer) {
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.image = ahb;
        b.oldLayout = b.newLayout = general;
        b.subresourceRange = {color, 0, 1, 0, 1};
        b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
        b.dstQueueFamilyIndex = vk.computeFamilyIdx;
        b.dstAccessMask = read ? VK_ACCESS_TRANSFER_READ_BIT : VK_ACCESS_TRANSFER_WRITE_BIT;
        fn.vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                0, 0, nullptr, 0, nullptr, 1, &b);
        VkImageCopy region{};
        region.srcSubresource = {color, 0, 0, 1};
        region.dstSubresource = {color, 0, layer, 1};
        region.extent = {full.width, full.height, 1};
        fn.vkCmdCopyImage(cb, read ? ahb : textures.back().image, general,
                         read ? textures.front().image : ahb, general, 1, &region);
        std::swap(b.srcQueueFamilyIndex, b.dstQueueFamilyIndex);
        std::swap(b.srcAccessMask, b.dstAccessMask);
        fn.vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                                0, 0, nullptr, 0, nullptr, 1, &b);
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
        fn.vkCmdBindPipeline(cb, compute, shaders[shader]);
        fn.vkCmdPushConstants(cb, pipelineLayout, cs, 0, sizeof(pc), &pc);
        fn.vkCmdDispatch(cb, grid.width, grid.height, 1);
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

    bool submit(unsigned current, bool midpoint) {
        const unsigned passes = midpoint ? 1 : count;
        for (unsigned i = 0; i < passes; ++i) {
            const auto cb = commands[i];
            check("vkResetCommandBuffer", fn.vkResetCommandBuffer(cb, 0));
            VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            check("vkBeginCommandBuffer", fn.vkBeginCommandBuffer(cb, &begin));
            if (!initialized) prepareImages(cb);
            barrier(cb);
            if (i == 0) copy(cb, input[current].image, true, sequence % 2);
            const Parameters data{float(i + 1) / float(passes + 1), sequence, 0, 0, scale, 0.5f};
            fn.vkCmdUpdateBuffer(cb, params, 0, sizeof(data), &data);
            barrier(cb);
            fn.vkCmdBindDescriptorSets(cb, compute, pipelineLayout, 0, 1, &set, 0, nullptr);
            if (i == 0) extract(cb);
            interpolate(cb);
            copy(cb, output[midpoint ? 1 : i].image, false, 0);
            check("vkEndCommandBuffer", fn.vkEndCommandBuffer(cb));
            VkSubmitInfo submitInfo{VK_STRUCTURE_TYPE_SUBMIT_INFO};
            submitInfo.commandBufferCount = 1;
            submitInfo.pCommandBuffers = &cb;
            check("vkResetFences", fn.vkResetFences(device, 1, &fences[i]));
            check("vkQueueSubmit", fn.vkQueueSubmit(vk.computeQueue, 1, &submitInfo, fences[i]));
            initialized = true;
        }
        ++sequence;
        return true;
    }
};

VulkanDll::VulkanDll(VulkanSession &vk) : state(std::make_unique<Impl>(vk)) {}
VulkanDll::~VulkanDll() = default;

bool VulkanDll::init(const char *path, const AhbImage *inputs, const std::vector<AhbImage> &outputs,
                     float inverseScale, bool half, bool performance) {
    auto &s = *state;
    if (!path || !*path || outputs.empty() || outputs.size() > s.commands.size() ||
        !(inverseScale >= 1 && inverseScale <= 4)) {
        initFailed("Invalid Vulkan DLL inputs");
        return false;
    }
    s.input = inputs;
    s.output = outputs.data();
    s.count = outputs.size();
    s.scale = inverseScale;
    s.full = inputs[0].extent;
    s.flow = {uint32_t(s.full.width / s.scale), uint32_t(s.full.height / s.scale)};
    if (s.flow.width < 128 || s.flow.height < 128) {
        initFailed("Optical flow %ux%u < 128x128", s.flow.width, s.flow.height);
        return false;
    }
    // Check the exact optimal-tiling usages in makeFeatures before allocating
    // the pyramid. A generic vkCreateImage failure obscures which format the
    // driver cannot use. The floating-point motion field is used even in FP32.
    struct ImageFormat { VkFormat format; const char *name; };
    constexpr ImageFormat formats[] = {
        {rgba, "R8G8B8A8_UNORM"},
        {VK_FORMAT_R8_UNORM, "R8_UNORM"},
        {VK_FORMAT_R16G16B16A16_SFLOAT, "R16G16B16A16_SFLOAT"},
    };
    for (const auto &entry : formats) {
        VkFormatProperties props{};
        vkGetPhysicalDeviceFormatProperties(s.vk.physicalDevice, entry.format, &props);
        VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
            VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        if (entry.format == rgba) needed |= VK_FORMAT_FEATURE_TRANSFER_SRC_BIT;
        if (const auto missing = needed & ~props.optimalTilingFeatures) {
            const char *usage = missing & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT ? "SAMPLED_IMAGE" :
                                missing & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT ? "STORAGE_IMAGE" :
                                missing & VK_FORMAT_FEATURE_TRANSFER_DST_BIT ? "TRANSFER_DST" : "TRANSFER_SRC";
            initFailed("%s missing %s (optimal tiling)", entry.name, usage);
            return false;
        }
    }
    try {
        s.makeFeatures(performance);
        s.makeSet();
        s.load(path, half, performance);
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = s.vk.commandPool;
        ai.commandBufferCount = s.count;
        check("vkAllocateCommandBuffers", s.fn.vkAllocateCommandBuffers(s.device, &ai, s.commands.data()));
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        for (unsigned i = 0; i < s.count; ++i)
            check("vkCreateFence", s.fn.vkCreateFence(s.device, &fi, nullptr, &s.fences[i]));
        return true;
    } catch (const std::exception &e) {
        initFailed("%s", e.what());
        __android_log_print(ANDROID_LOG_ERROR, "LSFG-DLL", "Setup failed: %s", e.what());
        return false;
    }
}

bool VulkanDll::submit(int current, bool midpointOnly) {
    try {
        return state->submit(current, midpointOnly);
    } catch (const std::exception &e) {
        __android_log_print(ANDROID_LOG_ERROR, "LSFG-DLL", "Frame failed: %s", e.what());
        return false;
    }
}

bool VulkanDll::wait(size_t pass) {
    auto &s = *state;
    return pass < s.count && s.fn.vkWaitForFences(s.device, 1, &s.fences[pass], VK_TRUE,
                                                  4000000000ULL) == VK_SUCCESS;
}

} // namespace lsfg_android
