#include "lsfg4_adapter.hpp"
#include "frameflow_adapter.hpp"
#include <vulkan/vulkan_android.h>
#include "classic31.hpp"
#include <android/log.h>
#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <memory>
#include <numeric>
#include <picosha2.h>
#include <stdexcept>
#include <vector>

namespace lsfg_android {
namespace {
constexpr char tag[] = "LSFG4VK";
using Clock = std::chrono::steady_clock;

bool supportsDirect(VkPhysicalDevice physical, VkDevice device, VkExtent2D extent,
                    AHardwareBuffer* const* buffers, unsigned count) {
    const auto query = reinterpret_cast<PFN_vkGetPhysicalDeviceImageFormatProperties2>(
        dlsym(RTLD_DEFAULT, "vkGetPhysicalDeviceImageFormatProperties2"));
    const auto inspect = reinterpret_cast<PFN_vkGetAndroidHardwareBufferPropertiesANDROID>(
        vkGetDeviceProcAddr(device, "vkGetAndroidHardwareBufferPropertiesANDROID"));
    if (!query || !inspect || !buffers) return false;
    // Match ahb_image_bridge.cpp. The AHB externalFormat sampling feature
    // mask is not the feature mask for a concrete RGBA8 storage view.
    VkPhysicalDeviceExternalImageFormatInfo external{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO};
    external.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID;
    VkPhysicalDeviceImageFormatInfo2 info{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2};
    info.pNext = &external;
    info.format = VK_FORMAT_R8G8B8A8_UNORM;
    info.type = VK_IMAGE_TYPE_2D;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT |
                 VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    VkExternalImageFormatProperties ext{VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES};
    VkImageFormatProperties2 props{VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2};
    props.pNext = &ext;
    if (query(physical, &info, &props) != VK_SUCCESS ||
        !(ext.externalMemoryProperties.externalMemoryFeatures & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT) ||
        extent.width > props.imageFormatProperties.maxExtent.width ||
        extent.height > props.imageFormatProperties.maxExtent.height) return false;
    for (unsigned i = 0; i < count; ++i) {
        VkAndroidHardwareBufferFormatPropertiesANDROID format{
            VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_FORMAT_PROPERTIES_ANDROID};
        VkAndroidHardwareBufferPropertiesANDROID buffer{
            VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID};
        buffer.pNext = &format;
        if (!buffers[i] || inspect(device, buffers[i], &buffer) != VK_SUCCESS ||
            format.format != info.format) return false;
    }
    return true;
}

void transferOwnership(VkCommandBuffer cb, VkImage image, bool acquire,
                       bool input, uint32_t family, bool copyInput = false) {
    const auto stage = copyInput ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    const VkAccessFlags access = copyInput ? VK_ACCESS_TRANSFER_READ_BIT : input ? VK_ACCESS_SHADER_READ_BIT :
                                       VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.image = image;
    b.oldLayout = b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    b.srcQueueFamilyIndex = acquire ? VK_QUEUE_FAMILY_EXTERNAL : family;
    b.dstQueueFamilyIndex = acquire ? family : VK_QUEUE_FAMILY_EXTERNAL;
    if (acquire) b.dstAccessMask = access;
    else b.srcAccessMask = access;
    vkCmdPipelineBarrier(cb,
        acquire ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : stage,
        acquire ? stage : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
        0, 0, nullptr, 0, nullptr, 1, &b);
}

std::vector<uint8_t> readDll(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto length = file.tellg();
    if (length <= 0 || length > 64 * 1024 * 1024)
        throw std::runtime_error("Cannot open LSFG library or invalid size");
    std::vector<uint8_t> bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), length))
        throw std::runtime_error("Cannot read LSFG library");
    return bytes;
}

// Driver-private pipelines only. Never persist DXBC, translated SPIR-V or
// model bytes. Android purges codeCacheDir on upgrades or storage pressure.
struct PipelineCache {
    VkDevice device;
    VkPipelineCache handle{};
    std::string file;
    size_t loaded = 0;
    static constexpr size_t limit = 24 * 1024 * 1024;
    PipelineCache(fg4::Executor& e, const char* dir) : device(e.dev) {
        if (!dir || !*dir) return;
        const auto& props = e.props;
        file = std::string(dir) + (e.gpu.mixedWeightDots ? "/fg4-half.vkc" : "/fg4-full.vkc");
        std::ifstream in(file, std::ios::binary | std::ios::ate);
        const auto length = in.tellg();
        VkPipelineCacheCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
        std::vector<uint8_t> bytes;
        constexpr size_t prefix = sizeof(uint32_t) + 64;
        if (length >= prefix + sizeof(VkPipelineCacheHeaderVersionOne) && length <= prefix + limit) {
            bytes.resize(size_t(length) - prefix);
            in.seekg(0);
            uint32_t driver{};
            std::string digest(64, ' ');
            in.read(reinterpret_cast<char*>(&driver), sizeof(driver));
            in.read(digest.data(), digest.size());
            in.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
            VkPipelineCacheHeaderVersionOne h{};
            std::memcpy(&h, bytes.data(), sizeof(h));
            if (in && driver == props.driverVersion && h.headerSize == sizeof(h) &&
                h.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE &&
                h.vendorID == props.vendorID && h.deviceID == props.deviceID &&
                !std::memcmp(h.pipelineCacheUUID, props.pipelineCacheUUID, VK_UUID_SIZE) &&
                picosha2::hash256_hex_string(bytes) == digest) {
                ci.initialDataSize = bytes.size();
                ci.pInitialData = bytes.data();
            }
        }
        if (vkCreatePipelineCache(device, &ci, nullptr, &handle) == VK_SUCCESS) {
            loaded = ci.initialDataSize;
        } else {
            handle = VK_NULL_HANDLE;
        }
    }
    ~PipelineCache() { if (handle) vkDestroyPipelineCache(device, handle, nullptr); }
    void save(uint32_t driver) const {
        size_t n = 0;
        if (!handle || vkGetPipelineCacheData(device, handle, &n, nullptr) != VK_SUCCESS ||
            n <= sizeof(VkPipelineCacheHeaderVersionOne) || n > limit || n == loaded) return;
        std::vector<uint8_t> bytes(n);
        if (vkGetPipelineCacheData(device, handle, &n, bytes.data()) != VK_SUCCESS) return;
        bytes.resize(n);
        const auto digest = picosha2::hash256_hex_string(bytes);
        const auto tmp = file + ".tmp";
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(&driver), sizeof(driver));
        out.write(digest.data(), digest.size());
        out.write(reinterpret_cast<const char*>(bytes.data()), n);
        out.close();
        if (!out || std::rename(tmp.c_str(), file.c_str()) != 0) std::remove(tmp.c_str());
    }
};

// Two output banks alternate independently of the input slot. Classic also
// rotates three feature sets, repeating after six pairs. Wait for the
// last generated frame before allowing another submit.
class BankedModel final {
    fg4::Executor executor;
    std::unique_ptr<fg4::Classic31> classic;
    VkCommandPool commands{};
    VkFence fence{};
    VkCommandBuffer cache[6][2][5]{};
    VkImage inputs[2];
    std::vector<VkImage> outputs;
    VkQueue queue;
    uint32_t family;
    bool pending = false, bootstrap = true;
    int bank = 0;

    VkCommandBuffer recorded(unsigned slot, unsigned factor) {
        VkCommandBuffer& entry = cache[bank][slot][bootstrap ? 0 : factor];
        if (entry)
            return entry;
        VkCommandBuffer cb{};
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = commands;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        fg4::check(vkAllocateCommandBuffers(executor.dev, &ai, &cb), "command buffer");
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        fg4::check(vkBeginCommandBuffer(cb, &begin), "begin frame");
        auto handoff = [&](bool acquire) {
            transferOwnership(cb, inputs[slot], acquire, true, family, bool(classic));
            for (unsigned i = 1; i < factor; ++i)
                transferOwnership(cb, outputs[firstOutput() + i - 1], acquire, false, family);
        };
        handoff(true);
        if (classic) classic->run(cb, bank, bootstrap, factor, inputs[slot]);
        else executor.run(cb, bank, bootstrap, factor, slot != 0);
        handoff(false);
        fg4::check(vkEndCommandBuffer(cb), "record frame");
        return entry = cb;
    }

  public:
    BankedModel(ff4::Device gpu, VkQueue q, uint32_t family, VkExtent2D size, float scale, VkImage first, VkImage second,
           const std::vector<VkImage>& targets)
        : executor(gpu, {int(size.width), int(size.height)}, scale, true), inputs{first, second},
          outputs(targets), queue(q), family(family) {}

    bool usesTiled() const { return executor.tiled; }
    unsigned firstOutput() const { return unsigned(bank % 2) * (executor.maxFactor - 1); }
    void init(const std::vector<uint8_t>& dll, const char* cacheDir, bool useClassic) {
        auto start = Clock::now();
        PipelineCache cache(executor, useClassic ? nullptr : cacheDir);
        executor.pipelineCache = cache.handle;
        if (useClassic) {
            classic = std::make_unique<fg4::Classic31>(executor);
            classic->init(dll, outputs);
        } else {
            executor.init(dll, inputs[0], outputs, 0, inputs[1], true);
        }
        executor.pipelineCache = VK_NULL_HANDLE;
        auto compiled = Clock::now();
        try { cache.save(executor.props.driverVersion); } catch (const std::exception&) {}
        __android_log_print(ANDROID_LOG_INFO, tag, "cache_bytes=%zu init_ms=%.1f save_ms=%.1f",
            cache.loaded, std::chrono::duration<double, std::milli>(compiled - start).count(),
            std::chrono::duration<double, std::milli>(Clock::now() - compiled).count());
        VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        ci.queueFamilyIndex = family;
        fg4::check(vkCreateCommandPool(executor.dev, &ci, nullptr, &commands), "command pool");
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fg4::check(vkCreateFence(executor.dev, &fi, nullptr, &fence), "frame fence");
        __android_log_print(
            ANDROID_LOG_INFO, tag,
            "LSFG %s ready extent=%dx%d scale=%.2f levels=%d passes=%zu memory=%.2fMiB direct=1 pyramid=%s probe_us=%.1f/%.1f",
            useClassic ? "3.1 Classic" : "4.0", executor.graph.screen.w, executor.graph.screen.h, executor.graph.scale, executor.graph.levels,
            executor.graph.steps.size(), double(executor.allocated) / (1024 * 1024),
            executor.tiled ? "tiled" : "original", executor.originalUs, executor.tiledUs);
    }
    ~BankedModel() {
        if (pending)
            vkWaitForFences(executor.dev, 1, &fence, VK_TRUE, UINT64_MAX);
        if (fence)
            vkDestroyFence(executor.dev, fence, nullptr);
        if (commands)
            vkDestroyCommandPool(executor.dev, commands, nullptr);
    }
    void submit(VkImage current, unsigned factor) {
        if ((current != inputs[0] && current != inputs[1]) || factor < 1 || factor > executor.maxFactor ||
            (bootstrap && factor != 1))
            throw std::invalid_argument("Invalid LSFG input or missing history");
        wait();
        const auto cb = recorded(current == inputs[1], factor);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cb;
        fg4::check(vkResetFences(executor.dev, 1, &fence), "reset frame fence");
        fg4::check(vkQueueSubmit(queue, 1, &si, fence), "submit frame");
        pending = true;
        bootstrap = false;
        bank = (bank + 1) % (classic ? 6 : 2);
    }
    void wait() {
        if (!pending)
            return;
        fg4::check(vkWaitForFences(executor.dev, 1, &fence, VK_TRUE, UINT64_MAX), "wait for frame");
        pending = false;
    }
};
} // namespace

struct Lsfg4Adapter::Impl {
    unsigned factor{};
    unsigned measuredFactor{};
    Clock::time_point start;
    std::array<double, 120> samples{};
    unsigned collected{};
    std::unique_ptr<BankedModel> banked;
    std::unique_ptr<FrameFlowAdapter> model31;

    void record() {
        samples[collected++] = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        if (collected < samples.size()) return;
        std::sort(samples.begin(), samples.end());
        const double mean = std::accumulate(samples.begin(), samples.end(), 0.0) / samples.size();
        __android_log_print(ANDROID_LOG_INFO, tag,
            "factor=%u pairs=%zu submit_to_final_fence_ms mean=%.3f p50=%.3f p95=%.3f",
            factor, samples.size(), mean, samples[59], samples[113]);
        collected = 0;
    }
};

Lsfg4Adapter::~Lsfg4Adapter() { delete state; }

bool Lsfg4Adapter::init(VkPhysicalDevice physical, VkDevice device, VkQueue queue, uint32_t family,
                            const char* path, const char* cacheDir, VkExtent2D extent, VkImage first, VkImage second, const VkImage* outputs,
                            AHardwareBuffer* const* buffers, unsigned count,
                            float inverseScale, int pyramidMode, bool mixed, bool* selectedTiled,
              bool legacy, bool classic, bool performance, int edgeGuard,
                            char* error, std::size_t errorCapacity) noexcept {
    try {
        auto s = std::make_unique<Impl>();
        if (legacy && !classic) {
            s->model31=std::make_unique<FrameFlowAdapter>();
            *selectedTiled=pyramidMode==2;
            if (!s->model31->init(physical, device, queue, family, path, extent, outputs,
                                  buffers, count, inverseScale, mixed, performance, edgeGuard,
                                  *selectedTiled, error, errorCapacity)) return false;
            state=s.release();
            return true;
        }
        if (!supportsDirect(physical, device, extent, buffers, count))
            throw std::runtime_error("LSFG requires Android RGBA8 storage buffers");
        s->banked = std::make_unique<BankedModel>(ff4::Device{physical, device, queue, family, pyramidMode, mixed, edgeGuard != 0}, queue, family,
                extent, 1.f / inverseScale, first, second, std::vector<VkImage>(outputs, outputs + count));
        s->banked->init(readDll(path), cacheDir, classic);
        *selectedTiled = s->banked->usesTiled();
        state = s.release();
        return true;
    } catch (const std::exception& e) {
        std::snprintf(error, errorCapacity, "%s: %s", classic ? "LSFG 3.1 Classic" : "LSFG 4.0", e.what());
        __android_log_print(ANDROID_LOG_ERROR, tag, "%s", error);
        return false;
    }
}

unsigned Lsfg4Adapter::nextOutput() const noexcept {
    return state->model31 ? 0 : state->banked->firstOutput();
}

bool Lsfg4Adapter::submit(VkImage current, unsigned factor) noexcept {
    try {
        if (state->model31) return state->model31->submit(current,factor);
        // Never mix different interpolation costs in one timing window.
        if (factor > 1 && factor != state->measuredFactor) {
            state->collected = 0;
            state->measuredFactor = factor;
        }
        state->factor = factor;
        state->start = Clock::now();
        state->banked->submit(current, factor);
        return true;
    } catch (const std::exception& e) {
        __android_log_print(ANDROID_LOG_ERROR, tag, "Submit failed: %s", e.what());
        return false;
    }
}

bool Lsfg4Adapter::wait(unsigned pass) noexcept {
    try {
        if (state->model31) return state->model31->wait(pass);
        state->banked->wait();
        if (state->factor > 1 && pass + 2 == state->factor) state->record();
        return true;
    } catch (const std::exception& e) {
        __android_log_print(ANDROID_LOG_ERROR, tag, "Wait failed: %s", e.what());
        return false;
    }
}

} // namespace lsfg_android
