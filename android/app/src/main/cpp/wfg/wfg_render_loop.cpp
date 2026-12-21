#include "wfg_render_loop.hpp"

#include "stream_wfg.hpp"

#include <volk.h>

#include <android/log.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <iterator>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

namespace xstreaming::wfg {
namespace {

constexpr VkFormat kWorkFormat = VK_FORMAT_R8G8B8A8_UNORM;
// A submitted Vulkan command cannot be cancelled safely after a host-side timeout. The old
// five-second deadline turned a temporarily slow, high-motion WFG dispatch into a permanent
// backend failure even though teardown immediately had to wait for the same queue to become
// idle. Wait for the submitted work here; real device/queue failures are still returned by
// Vulkan and handled by the render-loop failure path.
constexpr uint64_t kFenceTimeoutNs = UINT64_MAX;
constexpr uint64_t kAcquireTimeoutNs = 250'000'000ULL;
constexpr size_t kMaxQueuedFrames = 2;

#define WFG_LOOP_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "WFG-Loop", __VA_ARGS__)
#define WFG_LOOP_LOGW(...) __android_log_print(ANDROID_LOG_WARN, "WFG-Loop", __VA_ARGS__)
#define WFG_LOOP_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "WFG-Loop", __VA_ARGS__)

bool hasExtension(const std::vector<VkExtensionProperties>& extensions, const char* name) {
    return std::any_of(
        extensions.begin(),
        extensions.end(),
        [name](const VkExtensionProperties& extension) {
            return std::strcmp(extension.extensionName, name) == 0;
        }
    );
}

std::string classifyFailure(const char* message) {
    const std::string text = message == nullptr ? "" : message;
    if (text.find("AHB") != std::string::npos) return "ahb";
    if (text.find("surface") != std::string::npos) return "surface";
    if (text.find("swapchain") != std::string::npos ||
        text.find("present") != std::string::npos) return "present";
    if (text.find("fence") != std::string::npos) return "fence";
    if (text.find("command") != std::string::npos ||
        text.find("queue submit") != std::string::npos) return "command";
    if (text.find("unsupported") != std::string::npos ||
        text.find("compatible") != std::string::npos) return "unsupported";
    if (text.find("Vulkan") != std::string::npos ||
        text.find("device") != std::string::npos) return "vulkan";
    return "unknown";
}

struct VulkanSession {
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queueFamilyIndex = UINT32_MAX;
    VolkDeviceTable fn{};

    PFN_vkCreateAndroidSurfaceKHR createAndroidSurface = nullptr;
    PFN_vkDestroySurfaceKHR destroySurface = nullptr;
    PFN_vkGetPhysicalDeviceSurfaceSupportKHR getSurfaceSupport = nullptr;
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR getSurfaceCapabilities = nullptr;
    PFN_vkGetPhysicalDeviceSurfaceFormatsKHR getSurfaceFormats = nullptr;
};

struct OwnedImage {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    bool initialized = false;
};

struct ImportedImage {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
};

void destroyOwnedImage(VulkanSession& session, OwnedImage& image);
void destroyImportedImage(VulkanSession& session, ImportedImage& image);

uint32_t findMemoryType(
    VkPhysicalDevice physicalDevice,
    uint32_t typeBits,
    VkMemoryPropertyFlags required
) {
    VkPhysicalDeviceMemoryProperties properties{};
    vkGetPhysicalDeviceMemoryProperties(physicalDevice, &properties);
    for (uint32_t index = 0; index < properties.memoryTypeCount; ++index) {
        if (
            (typeBits & (1u << index)) != 0 &&
            (properties.memoryTypes[index].propertyFlags & required) == required
        ) {
            return index;
        }
    }
    return UINT32_MAX;
}

void destroySession(VulkanSession& session) {
    if (session.device != VK_NULL_HANDLE) {
        session.fn.vkDestroyDevice(session.device, nullptr);
        session.device = VK_NULL_HANDLE;
    }
    if (session.instance != VK_NULL_HANDLE) {
        vkDestroyInstance(session.instance, nullptr);
        session.instance = VK_NULL_HANDLE;
    }
}

void createSession(VulkanSession& session) {
    if (volkInitialize() != VK_SUCCESS) {
        throw std::runtime_error("Vulkan loader unavailable");
    }

    uint32_t instanceExtensionCount = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &instanceExtensionCount, nullptr);
    std::vector<VkExtensionProperties> instanceExtensions(instanceExtensionCount);
    vkEnumerateInstanceExtensionProperties(
        nullptr,
        &instanceExtensionCount,
        instanceExtensions.data()
    );
    if (
        !hasExtension(instanceExtensions, VK_KHR_SURFACE_EXTENSION_NAME) ||
        !hasExtension(instanceExtensions, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME)
    ) {
        throw std::runtime_error("Android Vulkan surface unsupported");
    }

    const char* enabledInstanceExtensions[] = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_KHR_ANDROID_SURFACE_EXTENSION_NAME,
    };
    VkApplicationInfo applicationInfo{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    applicationInfo.pApplicationName = "xstreaming-wfg";
    applicationInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    applicationInfo.pEngineName = "WinNative-WFG";
    applicationInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
    applicationInfo.apiVersion = VK_API_VERSION_1_1;

    VkInstanceCreateInfo instanceInfo{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    instanceInfo.pApplicationInfo = &applicationInfo;
    instanceInfo.enabledExtensionCount = std::size(enabledInstanceExtensions);
    instanceInfo.ppEnabledExtensionNames = enabledInstanceExtensions;
    if (vkCreateInstance(&instanceInfo, nullptr, &session.instance) != VK_SUCCESS) {
        throw std::runtime_error("Vulkan instance creation failed");
    }
    volkLoadInstance(session.instance);

    session.createAndroidSurface = reinterpret_cast<PFN_vkCreateAndroidSurfaceKHR>(
        vkGetInstanceProcAddr(session.instance, "vkCreateAndroidSurfaceKHR")
    );
    session.destroySurface = reinterpret_cast<PFN_vkDestroySurfaceKHR>(
        vkGetInstanceProcAddr(session.instance, "vkDestroySurfaceKHR")
    );
    session.getSurfaceSupport = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceSupportKHR>(
        vkGetInstanceProcAddr(session.instance, "vkGetPhysicalDeviceSurfaceSupportKHR")
    );
    session.getSurfaceCapabilities = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR>(
        vkGetInstanceProcAddr(session.instance, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR")
    );
    session.getSurfaceFormats = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceFormatsKHR>(
        vkGetInstanceProcAddr(session.instance, "vkGetPhysicalDeviceSurfaceFormatsKHR")
    );
    if (
        session.createAndroidSurface == nullptr ||
        session.destroySurface == nullptr ||
        session.getSurfaceSupport == nullptr ||
        session.getSurfaceCapabilities == nullptr ||
        session.getSurfaceFormats == nullptr
    ) {
        throw std::runtime_error("Vulkan WSI dispatch incomplete");
    }

    uint32_t physicalDeviceCount = 0;
    vkEnumeratePhysicalDevices(session.instance, &physicalDeviceCount, nullptr);
    std::vector<VkPhysicalDevice> physicalDevices(physicalDeviceCount);
    vkEnumeratePhysicalDevices(session.instance, &physicalDeviceCount, physicalDevices.data());

    constexpr const char* requiredDeviceExtensions[] = {
        VK_KHR_SWAPCHAIN_EXTENSION_NAME,
        VK_KHR_EXTERNAL_MEMORY_EXTENSION_NAME,
        VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME,
        VK_KHR_DEDICATED_ALLOCATION_EXTENSION_NAME,
        VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME,
        VK_KHR_BIND_MEMORY_2_EXTENSION_NAME,
        VK_KHR_SAMPLER_YCBCR_CONVERSION_EXTENSION_NAME,
        VK_KHR_MAINTENANCE1_EXTENSION_NAME,
    };

    for (VkPhysicalDevice candidate : physicalDevices) {
        uint32_t extensionCount = 0;
        vkEnumerateDeviceExtensionProperties(candidate, nullptr, &extensionCount, nullptr);
        std::vector<VkExtensionProperties> extensions(extensionCount);
        vkEnumerateDeviceExtensionProperties(candidate, nullptr, &extensionCount, extensions.data());
        bool extensionsSupported = true;
        for (const char* required : requiredDeviceExtensions) {
            if (!hasExtension(extensions, required)) {
                WFG_LOOP_LOGW("capability missing extension=%s", required);
                extensionsSupported = false;
            }
        }
        if (!extensionsSupported) {
            continue;
        }

        VkPhysicalDeviceFeatures features{};
        vkGetPhysicalDeviceFeatures(candidate, &features);
        if (!features.shaderStorageImageExtendedFormats) {
            WFG_LOOP_LOGW("capability missing feature=shaderStorageImageExtendedFormats");
            continue;
        }

        uint32_t queueCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &queueCount, nullptr);
        std::vector<VkQueueFamilyProperties> queueProperties(queueCount);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &queueCount, queueProperties.data());
        for (uint32_t index = 0; index < queueCount; ++index) {
            const VkQueueFlags required = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
            if ((queueProperties[index].queueFlags & required) == required) {
                session.physicalDevice = candidate;
                session.queueFamilyIndex = index;
                break;
            }
        }
        if (session.physicalDevice != VK_NULL_HANDLE) {
            break;
        }
    }
    if (session.physicalDevice == VK_NULL_HANDLE) {
        throw std::runtime_error("No WFG-compatible Vulkan device");
    }

    float priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queueInfo.queueFamilyIndex = session.queueFamilyIndex;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;

    VkPhysicalDeviceFeatures enabledFeatures{};
    enabledFeatures.shaderStorageImageExtendedFormats = VK_TRUE;
    VkPhysicalDeviceSamplerYcbcrConversionFeatures ycbcr{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES
    };
    ycbcr.samplerYcbcrConversion = VK_TRUE;

    VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    deviceInfo.pNext = &ycbcr;
    deviceInfo.queueCreateInfoCount = 1;
    deviceInfo.pQueueCreateInfos = &queueInfo;
    deviceInfo.enabledExtensionCount = std::size(requiredDeviceExtensions);
    deviceInfo.ppEnabledExtensionNames = requiredDeviceExtensions;
    deviceInfo.pEnabledFeatures = &enabledFeatures;
    if (vkCreateDevice(session.physicalDevice, &deviceInfo, nullptr, &session.device) != VK_SUCCESS) {
        throw std::runtime_error("Vulkan device creation failed");
    }
    volkLoadDeviceTable(&session.fn, session.device);
    session.fn.vkGetDeviceQueue(session.device, session.queueFamilyIndex, 0, &session.queue);

    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(session.physicalDevice, &properties);
    WFG_LOOP_LOGI(
        "session ready gpu=%s api=%u.%u.%u queue=%u",
        properties.deviceName,
        VK_VERSION_MAJOR(properties.apiVersion),
        VK_VERSION_MINOR(properties.apiVersion),
        VK_VERSION_PATCH(properties.apiVersion),
        session.queueFamilyIndex
    );
}

OwnedImage createOwnedImage(VulkanSession& session, uint32_t width, uint32_t height) {
    OwnedImage result{};
    VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = kWorkFormat;
    imageInfo.extent = {width, height, 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = VK_IMAGE_USAGE_SAMPLED_BIT |
        VK_IMAGE_USAGE_STORAGE_BIT |
        VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
        VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (session.fn.vkCreateImage(session.device, &imageInfo, nullptr, &result.image) != VK_SUCCESS) {
        throw std::runtime_error("WFG work image creation failed");
    }
    try {
        VkMemoryRequirements requirements{};
        session.fn.vkGetImageMemoryRequirements(session.device, result.image, &requirements);
        uint32_t memoryType = findMemoryType(
            session.physicalDevice,
            requirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
        );
        if (memoryType == UINT32_MAX) {
            throw std::runtime_error("WFG work image memory unsupported");
        }
        VkMemoryAllocateInfo allocationInfo{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocationInfo.allocationSize = requirements.size;
        allocationInfo.memoryTypeIndex = memoryType;
        if (
            session.fn.vkAllocateMemory(session.device, &allocationInfo, nullptr, &result.memory) !=
            VK_SUCCESS
        ) {
            throw std::runtime_error("WFG work image allocation failed");
        }
        if (session.fn.vkBindImageMemory(session.device, result.image, result.memory, 0) != VK_SUCCESS) {
            throw std::runtime_error("WFG work image bind failed");
        }
    } catch (...) {
        destroyOwnedImage(session, result);
        throw;
    }
    return result;
}

void destroyOwnedImage(VulkanSession& session, OwnedImage& image) {
    if (image.image != VK_NULL_HANDLE) {
        session.fn.vkDestroyImage(session.device, image.image, nullptr);
        image.image = VK_NULL_HANDLE;
    }
    if (image.memory != VK_NULL_HANDLE) {
        session.fn.vkFreeMemory(session.device, image.memory, nullptr);
        image.memory = VK_NULL_HANDLE;
    }
    image.initialized = false;
}

ImportedImage importHardwareBuffer(VulkanSession& session, AHardwareBuffer* buffer) {
    AHardwareBuffer_Desc description{};
    AHardwareBuffer_describe(buffer, &description);
    if (
        description.format != AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM &&
        description.format != AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM
    ) {
        throw std::runtime_error("WFG input AHB format unsupported");
    }

    VkAndroidHardwareBufferFormatPropertiesANDROID formatProperties{
        VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_FORMAT_PROPERTIES_ANDROID
    };
    VkAndroidHardwareBufferPropertiesANDROID properties{
        VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID
    };
    properties.pNext = &formatProperties;
    if (
        session.fn.vkGetAndroidHardwareBufferPropertiesANDROID(
            session.device,
            buffer,
            &properties
        ) != VK_SUCCESS
    ) {
        throw std::runtime_error("WFG input AHB properties failed");
    }

    VkExternalMemoryImageCreateInfo externalInfo{
        VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO
    };
    externalInfo.handleTypes =
        VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID;
    VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    imageInfo.pNext = &externalInfo;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = kWorkFormat;
    imageInfo.extent = {description.width, description.height, 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT |
        VK_IMAGE_USAGE_STORAGE_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    ImportedImage result{};
    if (session.fn.vkCreateImage(session.device, &imageInfo, nullptr, &result.image) != VK_SUCCESS) {
        throw std::runtime_error("WFG input AHB image creation failed");
    }

    VkMemoryDedicatedAllocateInfo dedicatedInfo{
        VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO
    };
    dedicatedInfo.image = result.image;
    VkImportAndroidHardwareBufferInfoANDROID importInfo{
        VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID
    };
    importInfo.pNext = &dedicatedInfo;
    importInfo.buffer = buffer;

    try {
        uint32_t memoryType = findMemoryType(session.physicalDevice, properties.memoryTypeBits, 0);
        if (memoryType == UINT32_MAX) {
            throw std::runtime_error("WFG input AHB memory unsupported");
        }
        VkMemoryAllocateInfo allocationInfo{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocationInfo.pNext = &importInfo;
        allocationInfo.allocationSize = properties.allocationSize;
        allocationInfo.memoryTypeIndex = memoryType;
        if (
            session.fn.vkAllocateMemory(session.device, &allocationInfo, nullptr, &result.memory) !=
            VK_SUCCESS
        ) {
            throw std::runtime_error("WFG input AHB allocation failed");
        }
        if (session.fn.vkBindImageMemory(session.device, result.image, result.memory, 0) != VK_SUCCESS) {
            throw std::runtime_error("WFG input AHB bind failed");
        }
    } catch (...) {
        destroyImportedImage(session, result);
        throw;
    }
    return result;
}

void destroyImportedImage(VulkanSession& session, ImportedImage& image) {
    if (image.image != VK_NULL_HANDLE) {
        session.fn.vkDestroyImage(session.device, image.image, nullptr);
    }
    if (image.memory != VK_NULL_HANDLE) {
        session.fn.vkFreeMemory(session.device, image.memory, nullptr);
    }
    image = {};
}

VkImageMemoryBarrier imageBarrier(
    VkImage image,
    VkImageLayout oldLayout,
    VkImageLayout newLayout,
    VkAccessFlags sourceAccess,
    VkAccessFlags destinationAccess,
    uint32_t sourceQueue = VK_QUEUE_FAMILY_IGNORED,
    uint32_t destinationQueue = VK_QUEUE_FAMILY_IGNORED
) {
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.srcAccessMask = sourceAccess;
    barrier.dstAccessMask = destinationAccess;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = sourceQueue;
    barrier.dstQueueFamilyIndex = destinationQueue;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.layerCount = 1;
    return barrier;
}

class RenderLoop {
public:
    RenderLoop(
        uint32_t width,
        uint32_t height,
        uint32_t flowShortSide,
        uint32_t targetFps,
        float refreshRate
    )
        : width_(width), height_(height), flowShortSide_(flowShortSide) {
        try {
            createSession(session_);
            for (OwnedImage& image : images_) {
                image = createOwnedImage(session_, width_, height_);
            }
            createCommandResources();
            const std::array<VkImage, 3> handles{
                images_[0].image,
                images_[1].image,
                images_[2].image,
            };
            DeviceContext context{
                .physicalDevice = session_.physicalDevice,
                .device = session_.device,
                .queue = session_.queue,
                .queueFamilyIndex = session_.queueFamilyIndex,
                .deviceFunctions = &session_.fn,
                .getDeviceProcAddr = vkGetDeviceProcAddr,
                .getPhysicalDeviceFeatures = vkGetPhysicalDeviceFeatures,
                .getPhysicalDeviceProperties = vkGetPhysicalDeviceProperties,
                .getPhysicalDeviceFormatProperties = vkGetPhysicalDeviceFormatProperties,
                .getPhysicalDeviceMemoryProperties = vkGetPhysicalDeviceMemoryProperties,
            };
            stream_ = std::make_unique<StreamWfg>(
                context,
                width_,
                height_,
                handles,
                flowShortSide_,
                targetFps,
                refreshRate
            );
            worker_ = std::thread(&RenderLoop::workerMain, this);
        } catch (...) {
            destroyResources();
            throw;
        }
    }

    ~RenderLoop() {
        stop();
        destroyResources();
    }

    void setOutputSurface(ANativeWindow* window, uint32_t width, uint32_t height) {
        if (window != nullptr) {
            ANativeWindow_acquire(window);
        }
        std::lock_guard lock(mutex_);
        if (pendingWindow_ != nullptr) {
            ANativeWindow_release(pendingWindow_);
        }
        pendingWindow_ = window;
        pendingSurfaceWidth_ = width;
        pendingSurfaceHeight_ = height;
        surfaceDirty_ = true;
        condition_.notify_one();
    }

    bool pushFrame(AHardwareBuffer* buffer, int64_t timestampNs, int64_t intervalNs) {
        if (buffer == nullptr || failed_.load(std::memory_order_acquire)) {
            return false;
        }
        AHardwareBuffer_acquire(buffer);
        std::lock_guard lock(mutex_);
        if (stopping_) {
            AHardwareBuffer_release(buffer);
            return false;
        }
        bool dropped = false;
        while (frames_.size() >= kMaxQueuedFrames) {
            AHardwareBuffer_release(frames_.front().buffer);
            frames_.pop_front();
            dropped = true;
        }
        if (dropped) {
            // The next queued frame is no longer guaranteed to follow the last processed frame.
            // Continuing with the old optical-flow history makes overload self-reinforcing:
            // larger motion costs more GPU time, which drops more frames and grows the gap again.
            queueDiscontinuity_ = true;
        }
        frames_.push_back({buffer, timestampNs, intervalNs});
        condition_.notify_one();
        return true;
    }

    bool failed() const {
        return failed_.load(std::memory_order_acquire);
    }

    uint64_t postedFrameCount() const {
        return postedFrameCount_.load(std::memory_order_acquire);
    }

    uint64_t capturedFrameCount() const {
        return capturedFrameCount_.load(std::memory_order_acquire);
    }

    uint64_t generatedFrameCount() const {
        return generatedFrameCount_.load(std::memory_order_acquire);
    }

    std::string failureReason() const {
        std::lock_guard lock(failureMutex_);
        return failureReason_;
    }

private:
    using Clock = std::chrono::steady_clock;

    struct Frame {
        AHardwareBuffer* buffer = nullptr;
        int64_t timestampNs = 0;
        int64_t intervalNs = 0;
        Clock::time_point queuedAt = Clock::now();
        bool discontinuity = false;
    };

    void createCommandResources() {
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = session_.queueFamilyIndex;
        if (
            session_.fn.vkCreateCommandPool(session_.device, &poolInfo, nullptr, &commandPool_) !=
            VK_SUCCESS
        ) {
            throw std::runtime_error("WFG transfer command pool creation failed");
        }
        VkCommandBufferAllocateInfo commandInfo{
            VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO
        };
        commandInfo.commandPool = commandPool_;
        commandInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        commandInfo.commandBufferCount = 1;
        if (
            session_.fn.vkAllocateCommandBuffers(
                session_.device,
                &commandInfo,
                &commandBuffer_
            ) != VK_SUCCESS
        ) {
            throw std::runtime_error("WFG transfer command buffer allocation failed");
        }
        VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        if (session_.fn.vkCreateFence(session_.device, &fenceInfo, nullptr, &fence_) != VK_SUCCESS) {
            throw std::runtime_error("WFG transfer fence creation failed");
        }
        VkSemaphoreCreateInfo semaphoreInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        if (
            session_.fn.vkCreateSemaphore(
                session_.device,
                &semaphoreInfo,
                nullptr,
                &imageAvailable_
            ) != VK_SUCCESS ||
            session_.fn.vkCreateSemaphore(
                session_.device,
                &semaphoreInfo,
                nullptr,
                &renderFinished_
            ) != VK_SUCCESS
        ) {
            throw std::runtime_error("WFG presentation semaphore creation failed");
        }
    }

    void beginCommand() {
        if (
            session_.fn.vkWaitForFences(
                session_.device,
                1,
                &fence_,
                VK_TRUE,
                kFenceTimeoutNs
            ) != VK_SUCCESS ||
            session_.fn.vkResetFences(session_.device, 1, &fence_) != VK_SUCCESS ||
            session_.fn.vkResetCommandBuffer(commandBuffer_, 0) != VK_SUCCESS
        ) {
            throw std::runtime_error("WFG transfer command reset failed");
        }
        VkCommandBufferBeginInfo beginInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if (session_.fn.vkBeginCommandBuffer(commandBuffer_, &beginInfo) != VK_SUCCESS) {
            throw std::runtime_error("WFG transfer command begin failed");
        }
    }

    void submitCommand(VkSemaphore waitSemaphore, VkSemaphore signalSemaphore) {
        if (session_.fn.vkEndCommandBuffer(commandBuffer_) != VK_SUCCESS) {
            throw std::runtime_error("WFG transfer command end failed");
        }
        VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        VkSubmitInfo submitInfo{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        if (waitSemaphore != VK_NULL_HANDLE) {
            submitInfo.waitSemaphoreCount = 1;
            submitInfo.pWaitSemaphores = &waitSemaphore;
            submitInfo.pWaitDstStageMask = &waitStage;
        }
        submitInfo.commandBufferCount = 1;
        submitInfo.pCommandBuffers = &commandBuffer_;
        if (signalSemaphore != VK_NULL_HANDLE) {
            submitInfo.signalSemaphoreCount = 1;
            submitInfo.pSignalSemaphores = &signalSemaphore;
        }
        if (session_.fn.vkQueueSubmit(session_.queue, 1, &submitInfo, fence_) != VK_SUCCESS) {
            throw std::runtime_error("WFG transfer queue submit failed");
        }
        if (
            session_.fn.vkWaitForFences(
                session_.device,
                1,
                &fence_,
                VK_TRUE,
                kFenceTimeoutNs
            ) != VK_SUCCESS
        ) {
            throw std::runtime_error("WFG transfer fence wait failed");
        }
    }

    void copyInput(AHardwareBuffer* buffer, uint32_t slot) {
        AHardwareBuffer_Desc description{};
        AHardwareBuffer_describe(buffer, &description);
        if (description.width != width_ || description.height != height_) {
            throw std::runtime_error("WFG input AHB extent changed");
        }
        ImportedImage imported = importHardwareBuffer(session_, buffer);
        try {
            beginCommand();
            std::array<VkImageMemoryBarrier, 2> before{
                imageBarrier(
                    imported.image,
                    VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_GENERAL,
                    0,
                    VK_ACCESS_TRANSFER_READ_BIT,
                    VK_QUEUE_FAMILY_EXTERNAL,
                    session_.queueFamilyIndex
                ),
                imageBarrier(
                    images_[slot].image,
                    images_[slot].initialized ? VK_IMAGE_LAYOUT_GENERAL
                                              : VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_GENERAL,
                    images_[slot].initialized ? VK_ACCESS_MEMORY_READ_BIT : 0,
                    VK_ACCESS_TRANSFER_WRITE_BIT
                ),
            };
            session_.fn.vkCmdPipelineBarrier(
                commandBuffer_,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT |
                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
                    VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT,
                0,
                0,
                nullptr,
                0,
                nullptr,
                before.size(),
                before.data()
            );

            VkImageCopy copy{};
            copy.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            copy.srcSubresource.layerCount = 1;
            copy.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            copy.dstSubresource.layerCount = 1;
            copy.extent = {width_, height_, 1};
            session_.fn.vkCmdCopyImage(
                commandBuffer_,
                imported.image,
                VK_IMAGE_LAYOUT_GENERAL,
                images_[slot].image,
                VK_IMAGE_LAYOUT_GENERAL,
                1,
                &copy
            );

            std::array<VkImageMemoryBarrier, 2> after{
                imageBarrier(
                    images_[slot].image,
                    VK_IMAGE_LAYOUT_GENERAL,
                    VK_IMAGE_LAYOUT_GENERAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_SHADER_READ_BIT
                ),
                imageBarrier(
                    imported.image,
                    VK_IMAGE_LAYOUT_GENERAL,
                    VK_IMAGE_LAYOUT_GENERAL,
                    VK_ACCESS_TRANSFER_READ_BIT,
                    0,
                    session_.queueFamilyIndex,
                    VK_QUEUE_FAMILY_EXTERNAL
                ),
            };
            session_.fn.vkCmdPipelineBarrier(
                commandBuffer_,
                VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                0,
                0,
                nullptr,
                0,
                nullptr,
                after.size(),
                after.data()
            );
            submitCommand(VK_NULL_HANDLE, VK_NULL_HANDLE);
            images_[slot].initialized = true;
        } catch (...) {
            destroyImportedImage(session_, imported);
            throw;
        }
        destroyImportedImage(session_, imported);
    }

    void destroySwapchain() {
        if (session_.device == VK_NULL_HANDLE) {
            return;
        }
        if (swapchain_ != VK_NULL_HANDLE) {
            session_.fn.vkDestroySwapchainKHR(session_.device, swapchain_, nullptr);
            swapchain_ = VK_NULL_HANDLE;
        }
        swapchainImages_.clear();
        swapchainImageInitialized_.clear();
        if (surface_ != VK_NULL_HANDLE) {
            session_.destroySurface(session_.instance, surface_, nullptr);
            surface_ = VK_NULL_HANDLE;
        }
        if (window_ != nullptr) {
            ANativeWindow_release(window_);
            window_ = nullptr;
        }
    }

    void applyOutputSurface(ANativeWindow* window, uint32_t requestedWidth, uint32_t requestedHeight) {
        session_.fn.vkDeviceWaitIdle(session_.device);
        destroySwapchain();
        window_ = window;
        if (window_ == nullptr) {
            return;
        }

        VkAndroidSurfaceCreateInfoKHR surfaceInfo{
            VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR
        };
        surfaceInfo.window = window_;
        if (
            session_.createAndroidSurface(
                session_.instance,
                &surfaceInfo,
                nullptr,
                &surface_
            ) != VK_SUCCESS
        ) {
            throw std::runtime_error("WFG Android surface creation failed");
        }

        VkBool32 supported = VK_FALSE;
        if (
            session_.getSurfaceSupport(
                session_.physicalDevice,
                session_.queueFamilyIndex,
                surface_,
                &supported
            ) != VK_SUCCESS ||
            supported != VK_TRUE
        ) {
            throw std::runtime_error("WFG queue cannot present to surface");
        }

        VkSurfaceCapabilitiesKHR capabilities{};
        if (
            session_.getSurfaceCapabilities(
                session_.physicalDevice,
                surface_,
                &capabilities
            ) != VK_SUCCESS ||
            (capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) == 0
        ) {
            throw std::runtime_error("WFG surface transfer destination unsupported");
        }

        uint32_t formatCount = 0;
        session_.getSurfaceFormats(session_.physicalDevice, surface_, &formatCount, nullptr);
        std::vector<VkSurfaceFormatKHR> formats(formatCount);
        session_.getSurfaceFormats(
            session_.physicalDevice,
            surface_,
            &formatCount,
            formats.data()
        );
        if (formats.empty()) {
            throw std::runtime_error("WFG surface has no formats");
        }
        VkSurfaceFormatKHR selectedFormat = formats.front();
        bool selectedFormatSupportsBlit = false;
        for (const VkSurfaceFormatKHR& format : formats) {
            VkFormatProperties formatProperties{};
            vkGetPhysicalDeviceFormatProperties(
                session_.physicalDevice,
                format.format,
                &formatProperties
            );
            const bool supportsBlit =
                (formatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT) != 0;
            if (
                supportsBlit &&
                (format.format == VK_FORMAT_R8G8B8A8_UNORM ||
                 format.format == VK_FORMAT_B8G8R8A8_UNORM) &&
                format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR
            ) {
                selectedFormat = format;
                selectedFormatSupportsBlit = true;
                break;
            }
        }
        if (!selectedFormatSupportsBlit) {
            throw std::runtime_error("WFG surface format cannot receive blits");
        }

        VkExtent2D extent = capabilities.currentExtent;
        if (extent.width == UINT32_MAX) {
            extent.width = std::clamp(
                requestedWidth,
                capabilities.minImageExtent.width,
                capabilities.maxImageExtent.width
            );
            extent.height = std::clamp(
                requestedHeight,
                capabilities.minImageExtent.height,
                capabilities.maxImageExtent.height
            );
        }
        uint32_t imageCount = capabilities.minImageCount + 1;
        if (capabilities.maxImageCount > 0) {
            imageCount = std::min(imageCount, capabilities.maxImageCount);
        }
        VkCompositeAlphaFlagBitsKHR compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        if ((capabilities.supportedCompositeAlpha & compositeAlpha) == 0) {
            compositeAlpha = static_cast<VkCompositeAlphaFlagBitsKHR>(
                capabilities.supportedCompositeAlpha &
                (~capabilities.supportedCompositeAlpha + 1)
            );
        }

        VkSwapchainCreateInfoKHR swapchainInfo{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        swapchainInfo.surface = surface_;
        swapchainInfo.minImageCount = imageCount;
        swapchainInfo.imageFormat = selectedFormat.format;
        swapchainInfo.imageColorSpace = selectedFormat.colorSpace;
        swapchainInfo.imageExtent = extent;
        swapchainInfo.imageArrayLayers = 1;
        swapchainInfo.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        swapchainInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        swapchainInfo.preTransform = capabilities.currentTransform;
        swapchainInfo.compositeAlpha = compositeAlpha;
        swapchainInfo.presentMode = VK_PRESENT_MODE_FIFO_KHR;
        swapchainInfo.clipped = VK_TRUE;
        if (
            session_.fn.vkCreateSwapchainKHR(
                session_.device,
                &swapchainInfo,
                nullptr,
                &swapchain_
            ) != VK_SUCCESS
        ) {
            throw std::runtime_error("WFG swapchain creation failed");
        }
        swapchainFormat_ = selectedFormat.format;
        swapchainExtent_ = extent;
        uint32_t swapchainImageCount = 0;
        session_.fn.vkGetSwapchainImagesKHR(
            session_.device,
            swapchain_,
            &swapchainImageCount,
            nullptr
        );
        swapchainImages_.resize(swapchainImageCount);
        session_.fn.vkGetSwapchainImagesKHR(
            session_.device,
            swapchain_,
            &swapchainImageCount,
            swapchainImages_.data()
        );
        swapchainImageInitialized_.assign(swapchainImageCount, false);
        WFG_LOOP_LOGI(
            "output surface ready extent=%ux%u format=%d images=%u",
            extent.width,
            extent.height,
            static_cast<int>(swapchainFormat_),
            swapchainImageCount
        );
    }

    bool present(VkImage source) {
        if (swapchain_ == VK_NULL_HANDLE) {
            return false;
        }
        uint32_t imageIndex = 0;
        VkResult acquireResult = session_.fn.vkAcquireNextImageKHR(
            session_.device,
            swapchain_,
            kAcquireTimeoutNs,
            imageAvailable_,
            VK_NULL_HANDLE,
            &imageIndex
        );
        if (acquireResult == VK_ERROR_OUT_OF_DATE_KHR ||
            acquireResult == VK_TIMEOUT ||
            acquireResult == VK_NOT_READY) {
            return false;
        }
        if (acquireResult != VK_SUCCESS && acquireResult != VK_SUBOPTIMAL_KHR) {
            throw std::runtime_error("WFG swapchain acquire failed");
        }

        beginCommand();
        std::array<VkImageMemoryBarrier, 2> before{
            imageBarrier(
                source,
                VK_IMAGE_LAYOUT_GENERAL,
                VK_IMAGE_LAYOUT_GENERAL,
                VK_ACCESS_MEMORY_WRITE_BIT,
                VK_ACCESS_TRANSFER_READ_BIT
            ),
            imageBarrier(
                swapchainImages_[imageIndex],
                swapchainImageInitialized_[imageIndex]
                    ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
                    : VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                0,
                VK_ACCESS_TRANSFER_WRITE_BIT
            ),
        };
        session_.fn.vkCmdPipelineBarrier(
            commandBuffer_,
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            0,
            0,
            nullptr,
            0,
            nullptr,
            before.size(),
            before.data()
        );

        VkImageBlit blit{};
        blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        blit.srcSubresource.layerCount = 1;
        blit.srcOffsets[1] = {
            static_cast<int32_t>(width_),
            static_cast<int32_t>(height_),
            1,
        };
        blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        blit.dstSubresource.layerCount = 1;
        blit.dstOffsets[1] = {
            static_cast<int32_t>(swapchainExtent_.width),
            static_cast<int32_t>(swapchainExtent_.height),
            1,
        };
        session_.fn.vkCmdBlitImage(
            commandBuffer_,
            source,
            VK_IMAGE_LAYOUT_GENERAL,
            swapchainImages_[imageIndex],
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            1,
            &blit,
            VK_FILTER_LINEAR
        );

        VkImageMemoryBarrier presentBarrier = imageBarrier(
            swapchainImages_[imageIndex],
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
            VK_ACCESS_TRANSFER_WRITE_BIT,
            0
        );
        session_.fn.vkCmdPipelineBarrier(
            commandBuffer_,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
            0,
            0,
            nullptr,
            0,
            nullptr,
            1,
            &presentBarrier
        );
        submitCommand(imageAvailable_, renderFinished_);
        swapchainImageInitialized_[imageIndex] = true;

        VkPresentInfoKHR presentInfo{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        presentInfo.waitSemaphoreCount = 1;
        presentInfo.pWaitSemaphores = &renderFinished_;
        presentInfo.swapchainCount = 1;
        presentInfo.pSwapchains = &swapchain_;
        presentInfo.pImageIndices = &imageIndex;
        VkResult presentResult = session_.fn.vkQueuePresentKHR(session_.queue, &presentInfo);
        if (presentResult == VK_ERROR_OUT_OF_DATE_KHR) {
            session_.fn.vkQueueWaitIdle(session_.queue);
            return false;
        }
        if (presentResult != VK_SUCCESS && presentResult != VK_SUBOPTIMAL_KHR) {
            throw std::runtime_error("WFG swapchain present failed");
        }
        if (session_.fn.vkQueueWaitIdle(session_.queue) != VK_SUCCESS) {
            throw std::runtime_error("WFG present queue wait failed");
        }
        postedFrameCount_.fetch_add(1, std::memory_order_release);
        return true;
    }

    void processFrame(Frame& frame) {
        const uint32_t slot = nextSlot_;
        nextSlot_ ^= 1u;
        copyInput(frame.buffer, slot);
        capturedFrameCount_.fetch_add(1, std::memory_order_release);

        // FrameTimeline supplies a nominal interval, not measured arrival jitter.
        // WFG always produces one midpoint. Leave the 60 Hz input path untouched.
        const bool pace = frame.intervalNs == 1'000'000'000LL / 30;
        const auto period = std::chrono::nanoseconds(frame.intervalNs);
        const auto realDeadline = frame.queuedAt + period;
        // FrameTimeline timestamps represent media cadence rather than GL arrival jitter. A gap
        // over 1.5 nominal intervals therefore means at least one source frame was discarded by
        // ImageReader or an upstream queue and must not reuse the previous pair's flow history.
        const int64_t maximumContinuousGap = frame.intervalNs > 0
            ? frame.intervalNs + std::max<int64_t>(frame.intervalNs / 2, 2'000'000LL)
            : 100'000'000LL;
        const bool reset = frame.discontinuity || !hasPreviousFrame_ ||
            frame.timestampNs <= lastTimestampNs_ ||
            frame.timestampNs - lastTimestampNs_ > maximumContinuousGap ||
            (pace && Clock::now() >= realDeadline);
        stream_->process(slot, reset);

        if (!reset) {
            generatedFrameCount_.fetch_add(1, std::memory_order_release);
            if (!pace) {
                present(images_[2].image);
            } else {
                // Space the starts of both blits. Include the first blit and
                // its fences in the half-period, never sleep an extra interval
                // for an already late pair, and never carry debt to the next.
                const auto start = Clock::now();
                const auto due = std::min(start + period / 2, realDeadline);
                if (due - start >= period / 4 && present(images_[2].image)) {
                    std::unique_lock lock(mutex_);
                    condition_.wait_until(lock, due, [this] {
                        return stopping_ || surfaceDirty_ || !frames_.empty();
                    });
                    if (stopping_ || surfaceDirty_) {
                        hasPreviousFrame_ = false;
                        return;
                    }
                }
            }
        }
        present(images_[slot].image);
        hasPreviousFrame_ = true;
        lastTimestampNs_ = frame.timestampNs;
    }

    void workerMain() {
        for (;;) {
            Frame frame{};
            ANativeWindow* nextWindow = nullptr;
            uint32_t nextSurfaceWidth = 0;
            uint32_t nextSurfaceHeight = 0;
            bool updateSurface = false;
            {
                std::unique_lock lock(mutex_);
                condition_.wait(lock, [this] {
                    return stopping_ || surfaceDirty_ || !frames_.empty();
                });
                if (stopping_) {
                    break;
                }
                if (surfaceDirty_) {
                    updateSurface = true;
                    nextWindow = pendingWindow_;
                    pendingWindow_ = nullptr;
                    nextSurfaceWidth = pendingSurfaceWidth_;
                    nextSurfaceHeight = pendingSurfaceHeight_;
                    surfaceDirty_ = false;
                }
                if (!frames_.empty()) {
                    frame = frames_.front();
                    frames_.pop_front();
                    frame.discontinuity = queueDiscontinuity_;
                    queueDiscontinuity_ = false;
                }
            }

            try {
                if (updateSurface) {
                    ANativeWindow* ownedWindow = nextWindow;
                    nextWindow = nullptr;
                    applyOutputSurface(ownedWindow, nextSurfaceWidth, nextSurfaceHeight);
                }
                if (frame.buffer != nullptr) {
                    processFrame(frame);
                }
            } catch (const std::exception& error) {
                WFG_LOOP_LOGE("render loop failed: %s", error.what());
                {
                    std::lock_guard failureLock(failureMutex_);
                    if (failureReason_.empty()) {
                        failureReason_ = classifyFailure(error.what());
                    }
                }
                failed_.store(true, std::memory_order_release);
                if (nextWindow != nullptr) {
                    ANativeWindow_release(nextWindow);
                }
                if (frame.buffer != nullptr) {
                    AHardwareBuffer_release(frame.buffer);
                }
                break;
            }
            if (frame.buffer != nullptr) {
                AHardwareBuffer_release(frame.buffer);
            }
        }

        std::lock_guard lock(mutex_);
        while (!frames_.empty()) {
            AHardwareBuffer_release(frames_.front().buffer);
            frames_.pop_front();
        }
    }

    void stop() {
        {
            std::lock_guard lock(mutex_);
            if (stopping_) {
                return;
            }
            stopping_ = true;
            condition_.notify_one();
        }
        if (worker_.joinable()) {
            worker_.join();
        }
        std::lock_guard lock(mutex_);
        if (pendingWindow_ != nullptr) {
            ANativeWindow_release(pendingWindow_);
            pendingWindow_ = nullptr;
        }
    }

    void destroyResources() {
        if (session_.device != VK_NULL_HANDLE) {
            session_.fn.vkDeviceWaitIdle(session_.device);
        }
        stream_.reset();
        destroySwapchain();
        if (session_.device != VK_NULL_HANDLE) {
            if (renderFinished_ != VK_NULL_HANDLE) {
                session_.fn.vkDestroySemaphore(session_.device, renderFinished_, nullptr);
                renderFinished_ = VK_NULL_HANDLE;
            }
            if (imageAvailable_ != VK_NULL_HANDLE) {
                session_.fn.vkDestroySemaphore(session_.device, imageAvailable_, nullptr);
                imageAvailable_ = VK_NULL_HANDLE;
            }
            if (fence_ != VK_NULL_HANDLE) {
                session_.fn.vkDestroyFence(session_.device, fence_, nullptr);
                fence_ = VK_NULL_HANDLE;
            }
            if (commandPool_ != VK_NULL_HANDLE) {
                session_.fn.vkDestroyCommandPool(session_.device, commandPool_, nullptr);
                commandPool_ = VK_NULL_HANDLE;
                commandBuffer_ = VK_NULL_HANDLE;
            }
            for (OwnedImage& image : images_) {
                destroyOwnedImage(session_, image);
            }
        }
        destroySession(session_);
    }

    const uint32_t width_;
    const uint32_t height_;
    const uint32_t flowShortSide_;
    VulkanSession session_{};
    std::array<OwnedImage, 3> images_{};
    std::unique_ptr<StreamWfg> stream_;

    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    VkCommandBuffer commandBuffer_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;
    VkSemaphore imageAvailable_ = VK_NULL_HANDLE;
    VkSemaphore renderFinished_ = VK_NULL_HANDLE;

    ANativeWindow* window_ = nullptr;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat swapchainFormat_ = VK_FORMAT_UNDEFINED;
    VkExtent2D swapchainExtent_{};
    std::vector<VkImage> swapchainImages_;
    std::vector<bool> swapchainImageInitialized_;

    mutable std::mutex mutex_;
    std::condition_variable condition_;
    std::deque<Frame> frames_;
    std::thread worker_;
    ANativeWindow* pendingWindow_ = nullptr;
    uint32_t pendingSurfaceWidth_ = 0;
    uint32_t pendingSurfaceHeight_ = 0;
    bool surfaceDirty_ = false;
    bool stopping_ = false;
    bool queueDiscontinuity_ = false;

    uint32_t nextSlot_ = 0;
    bool hasPreviousFrame_ = false;
    int64_t lastTimestampNs_ = 0;
    std::atomic<bool> failed_{false};
    std::atomic<uint64_t> capturedFrameCount_{0};
    std::atomic<uint64_t> generatedFrameCount_{0};
    std::atomic<uint64_t> postedFrameCount_{0};
    mutable std::mutex failureMutex_;
    std::string failureReason_;
};

std::mutex gLoopMutex;
std::shared_ptr<RenderLoop> gLoop;
std::string gLastFailureReason;

std::shared_ptr<RenderLoop> currentLoop() {
    std::lock_guard lock(gLoopMutex);
    return gLoop;
}

}  // namespace

int initRenderLoop(
    uint32_t width,
    uint32_t height,
    uint32_t flowShortSide,
    uint32_t targetFps,
    float refreshRate
) {
    if (
        width == 0 ||
        height == 0 ||
        (flowShortSide != 180 && flowShortSide != 252) ||
        targetFps == 0 ||
        refreshRate <= 0.0f
    ) {
        return kRenderLoopInvalidArgument;
    }
    shutdownRenderLoop();
    {
        std::lock_guard lock(gLoopMutex);
        gLastFailureReason.clear();
    }
    try {
        auto loop = std::make_shared<RenderLoop>(
            width,
            height,
            flowShortSide,
            targetFps,
            refreshRate
        );
        std::lock_guard lock(gLoopMutex);
        gLoop = std::move(loop);
        return kRenderLoopOk;
    } catch (const std::exception& error) {
        WFG_LOOP_LOGE("initialization failed: %s", error.what());
        const std::string failureReason = classifyFailure(error.what());
        {
            std::lock_guard lock(gLoopMutex);
            gLastFailureReason = failureReason;
        }
        if (failureReason == "unsupported") return kRenderLoopUnsupported;
        if (failureReason == "vulkan") return kRenderLoopVulkanUnavailable;
        return kRenderLoopInitializationFailed;
    }
}

void setRenderLoopOutputSurface(ANativeWindow* window, uint32_t width, uint32_t height) {
    std::shared_ptr<RenderLoop> loop = currentLoop();
    if (loop != nullptr) {
        loop->setOutputSurface(window, width, height);
    }
}

bool pushRenderLoopFrame(AHardwareBuffer* buffer, int64_t timestampNs, int64_t intervalNs) {
    std::shared_ptr<RenderLoop> loop = currentLoop();
    return loop != nullptr && loop->pushFrame(buffer, timestampNs, intervalNs);
}

bool isRenderLoopFailed() {
    std::shared_ptr<RenderLoop> loop = currentLoop();
    return loop == nullptr || loop->failed();
}

uint64_t getRenderLoopCapturedFrameCount() {
    std::shared_ptr<RenderLoop> loop = currentLoop();
    return loop == nullptr ? 0 : loop->capturedFrameCount();
}

uint64_t getRenderLoopGeneratedFrameCount() {
    std::shared_ptr<RenderLoop> loop = currentLoop();
    return loop == nullptr ? 0 : loop->generatedFrameCount();
}

uint64_t getRenderLoopPostedFrameCount() {
    std::shared_ptr<RenderLoop> loop = currentLoop();
    return loop == nullptr ? 0 : loop->postedFrameCount();
}

std::string getRenderLoopFailureReason() {
    std::shared_ptr<RenderLoop> loop = currentLoop();
    if (loop != nullptr) {
        return loop->failureReason();
    }
    std::lock_guard lock(gLoopMutex);
    return gLastFailureReason;
}

void shutdownRenderLoop() {
    std::shared_ptr<RenderLoop> loop;
    {
        std::lock_guard lock(gLoopMutex);
        loop = std::move(gLoop);
    }
    loop.reset();
}

}  // namespace xstreaming::wfg
