// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "graph.hpp"
#include "kernel.hpp"
#include "pyramid_probe.hpp"
#include <ff4/session.hpp>
#include <cstring>
#include <utility>
#include <future>
#include <atomic>

namespace fg4 {
inline void check(VkResult r, const char* where) {
    if (r != VK_SUCCESS)
        throw std::runtime_error(std::string(where) + " Vulkan error " + std::to_string(int(r)));
}
inline constexpr VkImageSubresourceRange rgba{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
inline VkFormat nativeFormat(Format f) {
    switch (f) {
    case Format::rgba16:
        return VK_FORMAT_R16G16B16A16_SFLOAT;
    case Format::rg16:
        return VK_FORMAT_R16G16_SFLOAT;
    case Format::r16:
        return VK_FORMAT_R16_SFLOAT;
    case Format::r8:
        return VK_FORMAT_R8_UNORM;
    default:
        return VK_FORMAT_R8G8B8A8_UNORM;
    }
}
inline VkDescriptorType typeOf(uint32_t slot) {
    if (slot == 0)
        return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    if (slot <= 2)
        return VK_DESCRIPTOR_TYPE_SAMPLER;
    return slot < 16 ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
}
struct Params {
    uint32_t originX, originY, alpha, hdr;
    float ratio, time;
    uint32_t padding[2]{};
};
static_assert(sizeof(Params) == 32);
struct Texture {
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
};
struct Kernel {
    std::vector<uint32_t> slots;
    VkDescriptorSetLayout descriptors{};
    VkPipelineLayout layout{};
    VkPipeline pipeline{};
};
struct Draw {
    int id{};
    Extent groups{};
    VkDescriptorSet set{};
    bool syncBefore = true;
};
class Executor {
  public:
    ff4::Device gpu;
    Plan graph;
    VkDevice dev;
    VkPipelineCache pipelineCache{}; // borrowed only while initializing
    VkDescriptorPool pool{};
    VkSampler linear[3]{};
    VkBuffer constants{};
    VkDeviceMemory host{};
    VkDeviceSize stride{}, allocated = 0;
    std::vector<Texture> images;
    std::vector<VkImageView> external;
    std::array<Kernel, 33> shaders;
    std::array<std::vector<Draw>, 2> work;
    size_t barrierCount = 0;
    bool mixedFeatures = false;
    // The AHB slot may change independently of history parity on a cadence reset.
    std::array<Draw, 2> otherInput{};
    std::array<std::array<Draw, 6>, 2> generate;
    std::array<std::array<Draw,6>,2> protect{};
    bool tiled = false;
    double originalUs = 0, tiledUs = 0;
    int zero{}, discard[4]{};
    unsigned maxFactor = 0;
    VkPhysicalDeviceMemoryProperties heaps{};
    VkPhysicalDeviceProperties props{};
    Executor(ff4::Device g, Extent e, float scale, bool mask)
        : gpu(g), graph(e, scale, mask), dev(g.device) {
        vkGetPhysicalDeviceMemoryProperties(gpu.physical, &heaps);
        vkGetPhysicalDeviceProperties(gpu.physical, &props);
    }
    Executor(const Executor&) = delete;
    Executor& operator=(const Executor&) = delete;
    ~Executor() {
        // The owner releases this object after its last submission completes.
        if (pool)
            vkDestroyDescriptorPool(dev, pool, nullptr);
        for (auto& k : shaders) {
            if (k.pipeline)
                vkDestroyPipeline(dev, k.pipeline, nullptr);
            if (k.layout)
                vkDestroyPipelineLayout(dev, k.layout, nullptr);
            if (k.descriptors)
                vkDestroyDescriptorSetLayout(dev, k.descriptors, nullptr);
        }
        for (auto s : linear)
            if (s)
                vkDestroySampler(dev, s, nullptr);
        if (constants)
            vkDestroyBuffer(dev, constants, nullptr);
        if (host)
            vkFreeMemory(dev, host, nullptr);
        for (auto v : external)
            if (v)
                vkDestroyImageView(dev, v, nullptr);
        for (auto& t : images) {
            if (t.view)
                vkDestroyImageView(dev, t.view, nullptr);
            if (t.image)
                vkDestroyImage(dev, t.image, nullptr);
            if (t.memory)
                vkFreeMemory(dev, t.memory, nullptr);
        }
    }
    VkDeviceMemory alloc(VkMemoryRequirements r, VkMemoryPropertyFlags f) {
        for (uint32_t i = 0; i < heaps.memoryTypeCount; ++i) {
            if (!(r.memoryTypeBits & (1u << i)) || (heaps.memoryTypes[i].propertyFlags & f) != f)
                continue;
            VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            a.allocationSize = r.size;
            a.memoryTypeIndex = i;
            VkDeviceMemory m{};
            check(vkAllocateMemory(dev, &a, nullptr, &m), "allocation");
            allocated += r.size;
            return m;
        }
        throw std::runtime_error("No matching memory type");
    }
    VkImageView view(VkImage image, VkFormat format) const {
        VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        info.image = image;
        info.format = format;
        info.subresourceRange = rgba;
        info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        VkImageView v{};
        check(vkCreateImageView(dev, &info, nullptr, &v), "image view");
        return v;
    }
    void makeImages() {
        // D3D11 allows absent inputs and dropped outputs at the pyramid tail.
        // Give every slot a valid view. The zero sample is never written.
        zero = graph.image({1, 1});
        for (auto& v : discard)
            v = graph.image({64, 64});
        images.resize(graph.images.size());
        for (size_t i = 0; i < images.size(); ++i) {
            auto& t = images[i];
            const auto& desc = graph.images[i];
            VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            info.format = nativeFormat(desc.format);
            info.imageType = VK_IMAGE_TYPE_2D;
            info.samples = VK_SAMPLE_COUNT_1_BIT;
            info.extent = {uint32_t(desc.size.w), uint32_t(desc.size.h), 1};
            info.arrayLayers = info.mipLevels = 1;
            info.usage =
                VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            VkFormatProperties fmt{};
            vkGetPhysicalDeviceFormatProperties(gpu.physical, info.format, &fmt);
            const auto needed =
                VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT | VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT;
            if ((fmt.optimalTilingFeatures & needed) != needed)
                throw std::runtime_error("Unsupported texture format " + std::to_string(info.format));
            check(vkCreateImage(dev, &info, nullptr, &t.image), "create image");
            VkMemoryRequirements r{};
            vkGetImageMemoryRequirements(dev, t.image, &r);
            t.memory = alloc(r, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            check(vkBindImageMemory(dev, t.image, t.memory, 0), "bind image");
            t.view = view(t.image, info.format);
        }
    }
    void makeKernel(const Module& mod, int id) {
        auto& k = shaders.at(id - 401);
        if (k.pipeline)
            return;
        Shader shader;
#ifdef FF4_ANDROID_PYRAMID
        if (id == 401 && gpu.pyramidMode == 2 && !fitsPyramid(props.limits, 16))
            throw std::runtime_error("Tiled requires 256 lanes and 4096 bytes of shared memory");
        if (id == 433) {
            static constexpr uint32_t edgeCode[] =
#include "ff4_edge.inc"
            ;
            shader.spirv.assign(std::begin(edgeCode), std::end(edgeCode));
            shader.bindings = {0,1,3,4,16};
            shader.x = shader.y = 16;
        } else if (id == 401 && (gpu.pyramidMode == 2 ||
            (gpu.pyramidMode == 0 && !fitsPyramid(props.limits, 32) && fitsPyramid(props.limits, 16)))) {
            tiled = true;
            shader.spirv.assign(std::begin(pyramidCode), std::end(pyramidCode));
            shader.bindings = {0, 2, 3, 16, 17, 18, 19, 20, 21, 22, 23};
            shader.x = shader.y = 16;
            shader.z = 1;
        } else
#endif
        {
            shader = mod.get(id, props.apiVersion < VK_API_VERSION_1_2, gpu.mixedWeightDots, mixedFeatures);
        }
#ifdef FF4_ANDROID_PYRAMID
        // Both implementations can use a common descriptor set layout.
        if (id == 401 && gpu.probeQueue) {
            for (uint32_t slot : {0u, 2u, 3u, 16u, 17u, 18u, 19u, 20u, 21u, 22u, 23u})
                if (std::find(shader.bindings.begin(), shader.bindings.end(), slot) == shader.bindings.end())
                    shader.bindings.push_back(slot);
        }
#endif
        createKernel(k, shader, id);
    }
    void createKernel(Kernel& k, const Shader& shader, int id) {
        auto& limits = props.limits;
        if (shader.x * shader.y * shader.z > limits.maxComputeWorkGroupInvocations ||
            shader.x > limits.maxComputeWorkGroupSize[0] || shader.y > limits.maxComputeWorkGroupSize[1])
            throw std::runtime_error("Unsupported workgroup in pass " + std::to_string(id));
        // The Vulkan 1.2 minimum for storage images may be too small
        // even on devices with a compatible workgroup size.
        const auto storage = std::count_if(shader.bindings.begin(), shader.bindings.end(),
                                           [](uint32_t b) { return b >= 16; });
        if (storage > limits.maxPerStageDescriptorStorageImages || storage > limits.maxDescriptorSetStorageImages)
            throw std::runtime_error("LSFG needs " + std::to_string(storage) +
                                     " storage images in pass " + std::to_string(id));
        k.slots = shader.bindings;
        std::vector<VkDescriptorSetLayoutBinding> slots;
        for (auto b : k.slots)
            slots.push_back({b, typeOf(b), 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        VkDescriptorSetLayoutCreateInfo di{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        di.bindingCount = uint32_t(slots.size());
        di.pBindings = slots.data();
        check(vkCreateDescriptorSetLayout(dev, &di, nullptr, &k.descriptors), "set layout");
        VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        li.setLayoutCount = 1;
        li.pSetLayouts = &k.descriptors;
        check(vkCreatePipelineLayout(dev, &li, nullptr, &k.layout), "pipeline layout");
        auto result = pipeline(k.layout, shader.spirv.data(), shader.spirv.size() * 4, k.pipeline);
        if (result != VK_SUCCESS)
            throw std::runtime_error("Kernel " + std::to_string(id) + " failed " + std::to_string(int(result)));
    }
    VkResult pipeline(VkPipelineLayout layout, const uint32_t* code, size_t bytes, VkPipeline& out) {
        VkShaderModuleCreateInfo si{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        si.codeSize = bytes;
        si.pCode = code;
        VkShaderModule m{};
        if (auto result = vkCreateShaderModule(dev, &si, nullptr, &m); result != VK_SUCCESS) return result;
        VkComputePipelineCreateInfo pi{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        pi.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        pi.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        pi.stage.module = m;
        pi.stage.pName = "main";
        pi.layout = layout;
        auto r = vkCreateComputePipelines(dev, pipelineCache, 1, &pi, nullptr, &out);
        vkDestroyShaderModule(dev, m, nullptr);
        return r;
    }
    void makeConstants(VkDeviceSize bytes, uint32_t count, bool dynamic = false) {
        const auto align = props.limits.minUniformBufferOffsetAlignment;
        stride = (bytes + align - 1) / align * align;
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = stride * count;
        bi.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        if (dynamic) bi.usage |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        check(vkCreateBuffer(dev, &bi, nullptr, &constants), "params buffer");
        VkMemoryRequirements r{};
        vkGetBufferMemoryRequirements(dev, constants, &r);
        host = alloc(r, dynamic ? VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT :
                        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        check(vkBindBufferMemory(dev, constants, host, 0), "params memory");
    }
    void makeParams(uint32_t alpha) {
        makeConstants(sizeof(Params), 6);
        void* mapped{};
        check(vkMapMemory(dev, host, 0, stride * 6, 0, &mapped), "map params");
        float times[] = {0.f, .5f, 1.f / 3, 2.f / 3, .25f, .75f};
        for (unsigned i = 0; i < 6; i++) {
            Params p{0, 0, alpha, 0, 1.f / graph.scale, times[i]};
            std::memcpy(static_cast<uint8_t*>(mapped) + i * stride, &p, sizeof(p));
        }
        vkUnmapMemory(dev, host);
        makeSamplers(false);
    }
    void makeSamplers(bool white) {
        for (int i = 0; i < (white ? 3 : 2); i++) {
            VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            si.magFilter = si.minFilter = VK_FILTER_LINEAR;
            si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
            si.addressModeU = si.addressModeV = si.addressModeW =
                i == 1 ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
            if (i == 2) si.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
            si.maxLod = VK_LOD_CLAMP_NONE;
            check(vkCreateSampler(dev, &si, nullptr, &linear[i]), "sampler");
        }
    }
    int descriptorImage(const Pass& p, uint32_t b) const {
        const bool out = b >= 16;
        const auto slot = b - (out ? 16 : 3);
        const auto& ids = out ? p.out : p.in;
        return slot < ids.size() ? ids[slot] : (out ? discard[slot % 4] : zero);
    }
    Draw bind(const Pass& p, int param = 0, int outIndex = 1, bool white = false, VkDeviceSize bytes = sizeof(Params)) {
        auto& k = shaders.at(p.id - 401);
        Draw draw{p.id, p.groups};
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = pool;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &k.descriptors;
        check(vkAllocateDescriptorSets(dev, &ai, &draw.set), "descriptor set");
        VkDescriptorBufferInfo bi{constants, param * stride, bytes};
        VkDescriptorImageInfo ii[24]{};
        VkWriteDescriptorSet writes[24]{};
        int count = 0;
        for (auto b : k.slots) {
            auto& w = writes[count++];
            w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w.dstSet = draw.set;
            w.dstBinding = b;
            w.descriptorCount = 1;
            w.descriptorType = typeOf(b);
            if (!b) {
                w.pBufferInfo = &bi;
                continue;
            }
            w.pImageInfo = &ii[b];
            if (b < 3) {
                ii[b].sampler = linear[white && b == 1 ? 2 : b - 1];
                continue;
            }
            const int index = descriptorImage(p, b);
            ii[b].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
            ii[b].imageView = index == Plan::source   ? external[0]
                              : index == Plan::output ? external.at(outIndex)
                                                      : images.at(index).view;
        }
        vkUpdateDescriptorSets(dev, count, writes, 0, nullptr);
        return draw;
    }
    // Schedule once, using the descriptor images actually bound, including
    // fallback UAVs. Each internal image has its own allocation. Reads wait
    // for the previous writer; storage accesses wait for all earlier users.
    // Keep a full compute barrier before each batch, including the first
    // (history crosses frames), and keep synthesis / guard barriers intact.
    void bindWork(int bank, bool coalesce) {
        auto& draws = work[bank];
        barrierCount = 0;
        if (!coalesce) {
            for (size_t i = 0; i < graph.synthBegin; ++i)
                draws.push_back(bind(graph.steps[i]));
            barrierCount = graph.synthBegin;
            return;
        }
        struct Access { size_t readAfter{}, writeAfter{}; };
        size_t begin = 0;
        for (const auto end : graph.sectionEnds) {
            std::vector<Access> deps(images.size());
            std::vector<std::vector<size_t>> batches;
            for (size_t i = begin; i < end; ++i) {
                const auto& pass = graph.steps[i];
                auto visit = [&](auto fn) {
                    for (auto b : shaders.at(pass.id - 401).slots) {
                        if (b < 3) continue;
                        int index = descriptorImage(pass, b);
                        if (index == Plan::source) continue; // read-only, first pass only
                        fn(deps.at(index), b >= 16);
                    }
                };
                size_t batch = 0;
                visit([&](const Access& d, bool storage) {
                    batch = std::max(batch, storage ? d.writeAfter : d.readAfter);
                });
                visit([&](Access& d, bool storage) {
                    d.writeAfter = std::max(d.writeAfter, batch + 1);
                    if (storage) d.readAfter = batch + 1;
                });
                if (batches.size() <= batch) batches.resize(batch + 1);
                batches[batch].push_back(i);
            }
            for (const auto& batch : batches) {
                for (auto i : batch) {
                    auto d = bind(graph.steps[i]);
                    d.syncBefore = i == batch.front();
                    draws.push_back(d);
                }
            }
            barrierCount += batches.size();
            begin = end;
        }
    }
    void makePool(uint32_t cap) {
        VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, cap},
                                        {VK_DESCRIPTOR_TYPE_SAMPLER, cap * 2},
                                        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, cap * 13},
                                        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, cap * 8}};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = cap;
        poolInfo.poolSizeCount = 4;
        poolInfo.pPoolSizes = sizes;
        check(vkCreateDescriptorPool(dev, &poolInfo, nullptr, &pool), "descriptor pool");
    }
    void init(const std::vector<uint8_t>& dll, VkImage input, const std::vector<VkImage>& outputs,
              unsigned alpha = 0, VkImage alternate = VK_NULL_HANDLE, bool twoSets = false) {
        const auto groupSize = outputs.size() / (twoSets ? 2 : 1);
        if (!input || !groupSize || groupSize > 3 || (twoSets && outputs.size() % 2) || pool)
            throw std::invalid_argument("Invalid engine arguments");
        maxFactor = unsigned(groupSize + 1);
        Module mod(dll);
        graph.build(0);
        // Compile each kernel exactly once. Distinct jobs own distinct entries
        // in shaders[] and only pass 401 writes tiled. A normal Vulkan pipeline
        // cache is internally synchronized. Join all jobs before binding sets.
        std::vector<int> ids;
        for (const auto& p : graph.steps)
            if (std::find(ids.begin(), ids.end(), p.id) == ids.end()) ids.push_back(p.id);
        if (gpu.edgeGuard) ids.push_back(433);
        std::atomic<size_t> next{0};
        auto compile = [&] {
            for (;;) {
                const size_t i = next.fetch_add(1, std::memory_order_relaxed);
                if (i >= ids.size()) return;
                makeKernel(mod, ids[i]);
            }
        };
        std::future<void> helpers[2];
        for (auto& helper : helpers) {
            try { helper = std::async(std::launch::async, compile); }
            catch (const std::system_error&) { break; }
        }
        compile();
        for (auto& helper : helpers) if (helper.valid()) helper.get();
        external.reserve(outputs.size() + 2);
        external.push_back(view(input, VK_FORMAT_R8G8B8A8_UNORM));
        for (auto output : outputs)
            external.push_back(view(output, VK_FORMAT_R8G8B8A8_UNORM));
        if (alternate)
            external.push_back(view(alternate, VK_FORMAT_R8G8B8A8_UNORM));
        makeImages();
        makeParams(alpha);
        uint32_t cap = uint32_t(2 * graph.steps.size() + (gpu.edgeGuard ? 28 : 16));
        makePool(cap);
#ifdef FF4_ANDROID_PYRAMID
        if (gpu.pyramidMode == 0 && !tiled && gpu.probeQueue && fitsPyramid(props.limits, 16)) {
            PyramidProbe probe{dev};
            tiled = probe.select(*this);
        }
#endif
        for (int i = 0; i < 2; i++) {
            graph.build(i);
            bindWork(i, graph.pairedFlow);
            if (alternate) {
                std::swap(external[0], external.back());
                otherInput[i] = bind(graph.steps.front());
                std::swap(external[0], external.back());
            }
            int n = 0;
            for (unsigned factor = 2; factor <= maxFactor; ++factor) {
                for (unsigned j = 1; j < factor; ++j) {
                    const int t = factor == 2 ? 1 : factor == 3 ? int(j + 1) : j == 2 ? 1 : j == 1 ? 4 : 5;
                    const int out=int(j + (twoSets ? i * groupSize : 0));
                    if (gpu.edgeGuard) {
                        Pass edge{433, graph.screen.divided(16,16),
                                  {graph.originals[1-i],graph.originals[i]}, {Plan::output}};
                        protect[i].at(n)=bind(edge,t,out);
                    }
                    generate[i].at(n++) = bind(graph.steps.back(), t, out);
                }
            }
        }
    }
    static void sync(VkCommandBuffer cb) {
        VkMemoryBarrier bar{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        bar.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        bar.dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             0, 1, &bar, 0, nullptr, 0, nullptr);
    }
    void reset(VkCommandBuffer cb) const {
        std::vector<VkImageMemoryBarrier> bars(images.size());
        for (size_t i = 0; i < images.size(); ++i) {
            auto& b = bars[i];
            b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            b.image = images[i].image;
            b.subresourceRange = rgba;
            b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        }
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0,
                             nullptr, 0, nullptr, uint32_t(bars.size()), bars.data());
        VkClearColorValue black{};
        for (auto& t : images)
            vkCmdClearColorImage(cb, t.image, VK_IMAGE_LAYOUT_GENERAL, &black, 1, &rgba);
        VkMemoryBarrier bar{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        bar.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        bar.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1,
                             &bar, 0, nullptr, 0, nullptr);
    }
    // A split pair must use the same bank and factor for both submissions,
    // in order on the same queue. The tail only reads the internal history
    // and motion fields; it never accesses the input or the first output AHB.
    enum class OutputBatch { All, First, Tail };
    void run(VkCommandBuffer cb, int bank, bool first, unsigned factor, bool alternate = false,
             VkQueryPool timestamps = VK_NULL_HANDLE, OutputBatch batch = OutputBatch::All) const {
        if (factor < 1 || factor > maxFactor || bank < 0 || bank > 1 ||
            (batch != OutputBatch::All && (first || factor < 3 || timestamps)))
            throw std::invalid_argument("Invalid frame index or multiplier");
        auto draw = [&](const Draw& d) {
            const auto& k = shaders[d.id - 401];
            vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, k.pipeline);
            vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, k.layout, 0, 1, &d.set, 0, nullptr);
            vkCmdDispatch(cb, d.groups.w, d.groups.h, 1);
        };
        if (first)
            reset(cb);
        const size_t workEnd = batch == OutputBatch::Tail ? 0 :
                (first || factor == 1) ? graph.prepareEnd : graph.synthBegin;
        for (size_t i = 0; i < workEnd; i++) {
            if (timestamps) {
                if (i == graph.prepareEnd)
                    vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestamps, 2);
                for (uint32_t j = 0; j < graph.flowStarts.size(); ++j)
                    if (i == graph.flowStarts[j])
                        vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestamps, 3 + j);
            }
            if (work[bank][i].syncBefore) sync(cb);
            draw(i == 0 && alternate ? otherInput[bank] : work[bank][i]);
        }
        if (!first && factor > 1) {
            if (timestamps)
                vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestamps, 7);
            // This barrier also covers the prefix in a preceding command buffer.
            sync(cb);
            const unsigned start = factor == 2 ? 0 : factor == 3 ? 1 : 3;
            const unsigned begin = batch == OutputBatch::Tail ? 1 : 0;
            const unsigned end = batch == OutputBatch::First ? 1 : factor - 1;
            for (unsigned i = begin; i < end; ++i)
                draw(generate[bank][start + i]);
            if (gpu.edgeGuard) {
                sync(cb);
                for (unsigned i = begin; i < end; ++i)
                    draw(protect[bank][start + i]);
            }
        }
    }
};
} // namespace fg4
