#include "lsfg_render_loop.hpp"
#include <volk.h>
#include "lsfg4_adapter.hpp"
#include "init_error.hpp"
#include "frame_continuity.hpp"
#include "android_vk_session.hpp"
#include "ahb_image_bridge.hpp"
#include "gpu_postprocess.hpp"
#include "nnapi_npu.hpp"
#include "nnapi_postprocess.hpp"
#include "cpu_postprocess.hpp"


#include <android/log.h>
#include <android/native_window.h>
#include <android/hardware_buffer.h>
#include <dlfcn.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <sys/system_properties.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <cstdlib>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "crash_reporter.hpp"

#define LOG_TAG "lsfg-vk-loop"
#define LOGE(...) ::lsfg_android::ring_logf(LOG_TAG, ANDROID_LOG_ERROR, __VA_ARGS__)
#define LOGW(...) ::lsfg_android::ring_logf(LOG_TAG, ANDROID_LOG_WARN,  __VA_ARGS__)
#define LOGI(...) ::lsfg_android::ring_logf(LOG_TAG, ANDROID_LOG_INFO,  __VA_ARGS__)

namespace lsfg_android {

namespace {

template <typename T>
unsigned long long log_handle_value(T handle) {
    if constexpr (std::is_pointer_v<T>) {
        return static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(handle));
    } else {
        return static_cast<unsigned long long>(handle);
    }
}

struct InputCopy;

struct State {
    bool bankedOutputs = false;
    bool lsfg4 = false;
    bool overlapInputs = false;
    InputCopy *copyAhead = nullptr;  // under mu, exclusively during a model-fence wait
    using Clock = std::chrono::steady_clock;

    std::mutex mu;
    bool initialized = false;
    std::unique_ptr<Lsfg4Adapter> adapter;
    bool hdr = false;
    float flowScale = 1.0f;
    int multiplier = 2;          // generationCount

    VulkanSession vk{};

    AhbImage inSlot[2]{};        // ping-pong inputs
    uint64_t framesCopied = 0;   // total inputs we've copied into a slot
    uint64_t presentsDone = 0;   // mirrors framegen's internal frameIdx

    // Vulkan swapchain state. When live, blitOutputToWindow takes the
    // GPU-only fast path: vkAcquireNextImageKHR → vkCmdBlitImage from the
    // framegen output AHB → vkQueuePresentKHR. This eliminates the CPU
    // memcpy (AHardwareBuffer_lock(CPU_READ) + ANativeWindow_lock +
    // per-row memcpy) that was the single biggest cost at multiplier ≥ 2.
    //
    // The WSI path is disabled when: the extension chain is missing
    // (hasSwapchain=false), any CPU post-process is active (NPU or CPU
    // filter — both mutate the destination in-place on CPU), or surface
    // creation failed on the current ANativeWindow. In those cases the
    // fallback CPU blit path is used transparently.
    struct SwapchainState {
        VkSurfaceKHR surface = VK_NULL_HANDLE;
        VkSwapchainKHR swapchain = VK_NULL_HANDLE;
        VkExtent2D extent{};
        VkFormat format = VK_FORMAT_UNDEFINED;
        std::vector<VkImage> images;
        // One acquire semaphore per slot, cycled round-robin. Vulkan spec
        // forbids reusing a semaphore until the corresponding acquire has
        // completed; N+1 is the safe lower bound.
        std::vector<VkSemaphore> acquireSems;
        // One render-done semaphore per swapchain image (vkQueuePresentKHR
        // waits on the image's semaphore before presenting).
        std::vector<VkSemaphore> renderSems;
        uint32_t acquireCursor = 0;
        bool outOfDate = false;
        // Set when an attempt to build the swapchain failed (e.g. the compute
        // queue family cannot present, or the surface rejects TRANSFER_DST
        // usage). Once set we stop retrying for the rest of the session and
        // use the CPU blit path exclusively. Cleared by destroySwapchain()
        // so a surface re-attach gets a fresh attempt.
        bool disabledForSession = false;
    } swap;
    // ANativeWindow width/height the swapchain was built for. When the
    // overlay reshapes (rare, mostly on orientation change), we recreate.
    uint32_t swapWinW = 0;
    uint32_t swapWinH = 0;
    std::atomic<bool> bypass{false}; // recording can bypass any selected multiplier
    std::atomic<int> outputMultiplier{1};
    // Auto-bypass triggered when framegen returns VK_ERROR_DEVICE_LOST during
    // presentContext. Distinct from the user-controlled multiplier so the user
    // toggle isn't silently flipped by a recoverable driver event. Cleared on
    // every initRenderLoop / context recreation — if the next session
    // succeeds, framegen runs again. Stuck-on means the next presentContext
    // would error too, so passthrough is the right behaviour anyway.
    std::atomic<bool> framegenAutoDisabled{false};
    bool npuPostProcessing = false;
    int npuPreset = 0;
    int npuUpscaleFactor = 1;
    float npuAmount = 0.5f;
    float npuRadius = 1.0f;
    float npuThreshold = 0.0f;
    bool npuFp16 = true;
    NnapiPostProcessor npuPost{};
    bool cpuPostProcessing = false;
    int cpuPreset = 0;
    float cpuStrength = 0.5f;
    float cpuSaturation = 0.5f;
    float cpuVibrance = 0.0f;
    float cpuVignette = 0.0f;
    CpuPostProcessor cpuPost{};
    bool gpuPostProcessing = false;
    int gpuStage = 1;
    int gpuMethod = 0;
    float gpuUpscaleFactor = 1.0f;
    float gpuSharpness = 0.5f;
    float gpuStrength = 0.5f;
    bool gpuNoopLogged = false;
    AhbImage gpuPostImage{};
    GpuPostProcessor gpuPost{};
    std::vector<AhbImage> outputs; // multiplier-many outputs

    // Output surface for the final blit. Owned (acquired from JNI).
    ANativeWindow *outWindow = nullptr;
    uint32_t outWidth = 0;
    uint32_t outHeight = 0;
    // Once we have produced a CPU buffer on this ANativeWindow (via
    // ANativeWindow_lock / setBuffersGeometry), the BufferQueue is bound to a
    // CPU producer. Mali (Bifrost/Valhall) and many other drivers will then
    // return VK_ERROR_NATIVE_WINDOW_IN_USE_KHR (-1000000001) for any subsequent
    // vkCreateAndroidSurfaceKHR on the same native window — the producer slot
    // can't be retargeted live. We track this taint per-attached window and
    // skip the WSI swapchain attempt entirely, avoiding the spammy retries seen
    // on Mali-G57 and the cascade where a failed surface creation correlates
    // with a DEVICE_LOST on framegen's compute queue. Reset on each
    // setOutputSurface(win) call, since a freshly-acquired ANativeWindow has
    // no producer yet.
    bool windowCpuProducerLocked = false;
    // Last geometry successfully passed to ANativeWindow_setBuffersGeometry.
    // We guard the call so it only fires when parameters actually change —
    // calling it on every blit triggers a SurfaceTexture buffer-queue
    // reconfiguration on some drivers that discards queued frames, leaving
    // the display frozen on the first posted frame.
    uint32_t winGeomW = 0;
    uint32_t winGeomH = 0;
    int      winGeomFmt = 0;
    // Feedback-loop gate: suppresses blits when framegen output luma is very
    // dark, indicating setSkipScreenshot failed and MediaProjection is capturing
    // the overlay instead of the game.  Keeping the overlay transparent lets the
    // next capture see the real game and breaks the loop.
    bool     lumaGateOpen      = false;
    uint32_t lumaGateDarkCount = 0;
    int64_t  lumaGateStartNs   = 0; // steady_clock ns at first suppressed dark frame

    // The custom deleter also returns the ImageReader slot to EGL.
    struct PendingFrame {
        std::shared_ptr<AHardwareBuffer> ahb;
        Clock::time_point queuedAt{};
        FrameTiming timing{};
    };
    std::deque<PendingFrame> pending;
    std::condition_variable pendingCv;
    std::atomic<bool> stopRequested{false};

    std::thread worker;

    struct BlitJob {
        bool valid = false;

        size_t firstOutput = 0;
        size_t outputCount = 0;
        int newSlot = 0;
        bool sharedClock = false;
        int64_t fractionalStepNs = 0;
        Clock::duration captureInterval{};
        Clock::time_point queuedAt{};
    };
    std::mutex blitMu;
    std::condition_variable blitCv;
    std::condition_variable blitDoneCv;
    BlitJob pendingBlit{};
    // Protected by blitMu. One job owns the shared output images at a time.
    size_t readyOutputs = 0;
    bool outputFailed = false;
    bool blitBusy = false;
    bool blitOutputsBusy = false;
    size_t blitFirstOutput = 0;
    bool blitSlotBusy[2] = {false, false};
    std::thread blitWorker;
    std::atomic<int64_t> lastBlitWorkNs{0};


    VkFence copyFence = VK_NULL_HANDLE;
    std::atomic<uint64_t> generatedFrames{0};
    std::atomic<uint64_t> expiredFrames{0};
    // Counts every successful post (CPU blit or WSI present) to the overlay.
    // This is the ground-truth "frames on screen" metric — includes real
    // captures AND LSFG-generated frames. Used by the HUD total-fps counter
    // instead of the old `capturedFps + genFps` which double-counted.
    std::atomic<uint64_t> postedFrames{0};
    // Counts input frames accepted by the render loop. The original LSFG app
    // uses this as a "unique capture" counter because MediaProjection can
    // deliver duplicate 120 Hz buffers for a 60 Hz game. PeaSyo feeds decoded
    // video frames instead; applying duplicate suppression here drops valid
    // stream frames and destabilises motion interpolation.
    std::atomic<uint64_t> uniqueCaptures{0};

    // Ring buffer of recent post timestamps (ns from CLOCK_MONOTONIC, via
    // steady_clock). Consumed by the HUD frame-pacing graph to show real
    // frame-to-frame intervals instead of rolling counts.
    static constexpr size_t kPostRingSize = 128;
    std::atomic<uint64_t> postRingTimestamps[kPostRingSize]{};
    std::atomic<uint64_t> postRingHead{0};

    std::atomic<uint32_t> pushLogCount{0};
    std::atomic<uint32_t> blitLogCount{0};

    // Snapshot of the last completed kProfileWindow rolling window. Updated
    // atomically by the worker thread when a window closes (see workerThread,
    // ProfileAccum). Layout: [copyNs, presentNs, waitIdleNs, blitNs, totalNs,
    // samples]. Each value is the SUM over the window — divide by samples to
    // get the per-frame average. samples == 0 means no window has completed
    // since session start.
    // Publish the load decision (timing, skips and cadence) as one window.
    std::mutex profileMu;
    int64_t profileSerial = 0;
    int64_t profileLateHistory = 0;
    int64_t profileFactor = 0;
    int64_t profileInterval = 0;
    std::atomic<int64_t> profileSnapshotCopyNs{0};
    std::atomic<int64_t> profileSnapshotPresentNs{0};
    std::atomic<int64_t> profileSnapshotWaitIdleNs{0};
    std::atomic<int64_t> profileSnapshotBlitNs{0};
    std::atomic<int64_t> profileSnapshotTotalNs{0};
    std::atomic<int64_t> profileSnapshotQueueNs{0};
    std::atomic<int64_t> profileSnapshotLatencyNs{0};
    std::atomic<int64_t> profileSnapshotBlitCount{0};
    std::atomic<int64_t> profileSnapshotSamples{0};
    std::atomic<bool> shizukuTimingEnabled{false};
    std::atomic<int64_t> shizukuSampleTimestampNs{0};
    std::atomic<int64_t> shizukuFrameTimeNs{0};
    std::atomic<int64_t> shizukuPacingJitterNs{0};

    // Auto uses the display period. Zero (manual or unknown) posts all
    // timely predictions at media cadence, leaving selection to SurfaceTexture.
    std::atomic<int64_t> vsyncPeriodNs{0};

    // User-tunable pacing parameters. Read on every pacing iteration so changes
    // via setPacingParams() take effect without a context re-init.
    std::atomic<int> targetFpsCapHz{0};      // 0 = unlimited
    std::atomic<int64_t> emaAlphaMicro{125000};  // α * 1e6, default 0.125
    std::atomic<int64_t> outlierRatioMicro{4000000}; // ratio * 1e6, default 4.0
    std::atomic<int64_t> vsyncSlackNs{2'000'000};    // default 2 ms
    std::atomic<int> queueDepth{4};
};

State g{};

struct ShizukuTimingSample {
    bool enabled = false;
    int64_t timestampNs = 0;
    int64_t frameTimeNs = 0;
    int64_t pacingJitterNs = 0;
};

struct OutputWindowSnapshot {
    ANativeWindow *window = nullptr;
    uint32_t width = 0;
    uint32_t height = 0;
    bool cpuProducerLocked = false;

    OutputWindowSnapshot() = default;
    OutputWindowSnapshot(const OutputWindowSnapshot &) = delete;
    OutputWindowSnapshot &operator=(const OutputWindowSnapshot &) = delete;

    OutputWindowSnapshot(OutputWindowSnapshot &&other) noexcept {
        *this = std::move(other);
    }

    OutputWindowSnapshot &operator=(OutputWindowSnapshot &&other) noexcept {
        if (this != &other) {
            reset();
            window = other.window;
            width = other.width;
            height = other.height;
            cpuProducerLocked = other.cpuProducerLocked;
            other.window = nullptr;
            other.width = 0;
            other.height = 0;
            other.cpuProducerLocked = false;
        }
        return *this;
    }

    ~OutputWindowSnapshot() {
        reset();
    }

    void reset() {
        if (window != nullptr) {
            ANativeWindow_release(window);
            window = nullptr;
        }
        width = 0;
        height = 0;
        cpuProducerLocked = false;
    }

    explicit operator bool() const {
        return window != nullptr;
    }
};

OutputWindowSnapshot acquireOutputWindowSnapshot() {
    std::lock_guard<std::mutex> lock(g.mu);
    OutputWindowSnapshot snapshot;
    if (g.outWindow != nullptr) {
        ANativeWindow_acquire(g.outWindow);
        snapshot.window = g.outWindow;
        snapshot.width = g.outWidth;
        snapshot.height = g.outHeight;
        snapshot.cpuProducerLocked = g.windowCpuProducerLocked;
    }
    return snapshot;
}

ShizukuTimingSample loadShizukuTimingSample() {
    return {
        .enabled = g.shizukuTimingEnabled.load(std::memory_order_relaxed),
        .timestampNs = g.shizukuSampleTimestampNs.load(std::memory_order_relaxed),
        .frameTimeNs = g.shizukuFrameTimeNs.load(std::memory_order_relaxed),
        .pacingJitterNs = g.shizukuPacingJitterNs.load(std::memory_order_relaxed),
    };
}

// Apply pacing tunables to `g` with sane clamps. Zero/negative values for
// non-cap fields fall back to defaults so partial updates from JNI can't
// accidentally disable the pacer.
void applyPacingParamsImpl(int targetFpsCap, float emaAlpha, float outlierRatio,
                           float vsyncSlackMs, int queueDepth) {
    if (targetFpsCap < 0) targetFpsCap = 0;
    if (targetFpsCap > 0 && targetFpsCap < 15) targetFpsCap = 15;
    if (targetFpsCap > 240) targetFpsCap = 240;
    g.targetFpsCapHz.store(targetFpsCap, std::memory_order_relaxed);

    if (emaAlpha < 0.05f || emaAlpha > 0.5f || !std::isfinite(emaAlpha)) emaAlpha = 0.125f;
    g.emaAlphaMicro.store(static_cast<int64_t>(emaAlpha * 1'000'000.0), std::memory_order_relaxed);

    if (outlierRatio < 2.0f || outlierRatio > 8.0f || !std::isfinite(outlierRatio)) outlierRatio = 4.0f;
    g.outlierRatioMicro.store(static_cast<int64_t>(outlierRatio * 1'000'000.0), std::memory_order_relaxed);

    if (vsyncSlackMs < 1.0f || vsyncSlackMs > 5.0f || !std::isfinite(vsyncSlackMs)) vsyncSlackMs = 2.0f;
    g.vsyncSlackNs.store(static_cast<int64_t>(vsyncSlackMs * 1'000'000.0), std::memory_order_relaxed);

    if (queueDepth < 2) queueDepth = 2;
    if (queueDepth > 6) queueDepth = 6;
    g.queueDepth.store(queueDepth, std::memory_order_relaxed);
}

float clamp01(float value) {
    return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
}

float clampScale(float value) {
    return value < 1.0f ? 1.0f : (value > 2.0f ? 2.0f : value);
}

const char *gpuMethodName(int method) {
    switch (method) {
        case 0: return "FSR1_EASU_RCAS";
        case 1: return "AMD_CAS";
        case 2: return "NVIDIA_NIS";
        case 3: return "LANCZOS";
        case 4: return "BICUBIC";
        case 5: return "BILINEAR";
        case 6: return "CATMULL_ROM";
        case 7: return "MITCHELL_NETRAVALI";
        case 8: return "ANIME4K_ULTRAFAST";
        case 9: return "ANIME4K_RESTORE";
        case 10: return "XBRZ";
        case 11: return "EDGE_DIRECTED";
        case 12: return "UNSHARP_MASK";
        case 13: return "LUMA_SHARPEN";
        case 14: return "CONTRAST_ADAPTIVE";
        case 15: return "DEBAND";
        default: return "FSR1_EASU_RCAS";
    }
}

const char *gpuStageName(int stage) {
    return stage == 0 ? "before_lsfg" : "after_lsfg";
}

bool gpuWantsPreLsfg() {
    return g.gpuPostProcessing && g.gpuStage == 0;
}

bool gpuWantsPostLsfg() {
    return g.gpuPostProcessing && g.gpuStage != 0;
}

void noteGpuShaderPassPending() {
    if (!g.gpuPostProcessing || g.gpuNoopLogged) return;
    g.gpuNoopLogged = true;
    LOGI("GPU method %s active stage=%s scale=%.2f sharp=%.2f strength=%.2f",
         gpuMethodName(g.gpuMethod), gpuStageName(g.gpuStage),
         g.gpuUpscaleFactor, g.gpuSharpness, g.gpuStrength);
}

// Keep consecutive posts apart where the display has room, but never sleep
// past a real frame's deadline just to show an extra synthetic frame.
void sleepUntilVsyncAligned(State::Clock::time_point started,
                            State::Clock::time_point deadline,
                            State::Clock::time_point realDeadline) {
    const auto period = g.vsyncPeriodNs.load(std::memory_order_relaxed);
    const auto slack = g.vsyncSlackNs.load(std::memory_order_relaxed);
    if (period > slack) {
        // The blit itself consumes part of this slot. Charging it twice
        // causes small delays to accumulate across the three 4x outputs.
        const auto earliest = started + std::chrono::nanoseconds(period - slack);
        deadline = std::max(deadline, earliest);
    }
    std::this_thread::sleep_until(std::min(deadline, realDeadline));
}

// Record a successful post (CPU blit or WSI present) for HUD metrics.
// Increments postedFrames and pushes the current steady-clock timestamp into
// the ring buffer so the pacing graph can compute real inter-frame intervals.
void recordOverlayPost() {
    g.postedFrames.fetch_add(1, std::memory_order_relaxed);
    const uint64_t nowNs = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            State::Clock::now().time_since_epoch()).count());
    const uint64_t slot = g.postRingHead.fetch_add(1, std::memory_order_relaxed)
                          % State::kPostRingSize;
    g.postRingTimestamps[slot].store(nowNs, std::memory_order_relaxed);
}

// ---- Vulkan swapchain helpers ------------------------------------------------
//
// The swapchain lives on top of the overlay's ANativeWindow and provides the
// GPU-only output path: generated frames are vkCmdBlitImage'd from their AHB
// storage directly into the swapchain image and presented via vkQueuePresentKHR.
// No CPU touch of the pixel data.
//
// DEFAULT OFF. An earlier run on Adreno 840 / Android 14 crashed in a driver
// call during createSwapchain before any of the per-step LOGIs could fire —
// the Adreno compute queue reports `vkGetPhysicalDeviceSurfaceSupportKHR =
// VK_TRUE` but then crashes inside `vkQueuePresentKHR` (known quirk on some
// Qualcomm revisions). Keeping the code path in-tree with aggressive logging
// so future device revisions / validation work can flip this flag without
// another refactor. PeaSyo's frame-generation path needs the same fast output
// route as the LSFG reference app; otherwise every generated frame falls back
// to CPU lock/memcpy/unlock and 2x output is not sustainable.
// Upstream's WSI output path is stable in the standalone LSFG app, but the
// PeaSyo integration presents into a GLSurfaceView/SurfaceTexture consumer
// chain instead of LSFG's original windowing path. After the 0.1.2 sync that
// path regressed into "native loop alive but app-side black screen" sessions
// on real devices while CPU blit remained stable. Keep the swapchain code in
// tree for future re-evaluation, but route the integrated app through the
// proven CPU blit path for now.
constexpr bool kEnableWsiSwapchain = false;

void destroySwapchain() {
    // Must drain every in-flight ring submission before touching the images
    // — the swapchain images are referenced by recorded CBs via barriers and
    // destroying them while those CBs are still executing = SIGSEGV on some
    // drivers (observed on Qualcomm). vkDeviceWaitIdle is the sledgehammer.
    if (g.vk.device != VK_NULL_HANDLE && g.vk.fn.vkDeviceWaitIdle != nullptr) {
        g.vk.fn.vkDeviceWaitIdle(g.vk.device);
    }

    if (g.vk.fn.vkDestroySemaphore != nullptr) {
        for (VkSemaphore s : g.swap.acquireSems) {
            if (s != VK_NULL_HANDLE) g.vk.fn.vkDestroySemaphore(g.vk.device, s, nullptr);
        }
        for (VkSemaphore s : g.swap.renderSems) {
            if (s != VK_NULL_HANDLE) g.vk.fn.vkDestroySemaphore(g.vk.device, s, nullptr);
        }
    }
    g.swap.acquireSems.clear();
    g.swap.renderSems.clear();
    g.swap.images.clear();
    g.swap.acquireCursor = 0;
    g.swap.outOfDate = false;
    g.swap.disabledForSession = false;

    if (g.swap.swapchain != VK_NULL_HANDLE && g.vk.fn.vkDestroySwapchainKHR != nullptr) {
        g.vk.fn.vkDestroySwapchainKHR(g.vk.device, g.swap.swapchain, nullptr);
        g.swap.swapchain = VK_NULL_HANDLE;
    }
    if (g.swap.surface != VK_NULL_HANDLE && g.vk.instance != VK_NULL_HANDLE) {
        if (g.vk.pfnDestroySurfaceKHR != nullptr) {
            g.vk.pfnDestroySurfaceKHR(g.vk.instance, g.swap.surface, nullptr);
        } else {
            LOGW("destroySwapchain: pfnDestroySurfaceKHR missing, leaking surface handle");
        }
        g.swap.surface = VK_NULL_HANDLE;
    }
    g.swap.extent = {0, 0};
    g.swap.format = VK_FORMAT_UNDEFINED;
}

// Build (or rebuild) the swapchain on the current outWindow. Returns true if
// the WSI path is live after this call; false means the caller must fall back
// to the CPU blit path for this session.
//
// Safe to call multiple times; previous swapchain is torn down first.
bool createSwapchain() {
    OutputWindowSnapshot outputWindow = acquireOutputWindowSnapshot();
    LOGI("createSwapchain: enter outWindow=%p hasSwapchain=%d enable=%d cpuTainted=%d",
         static_cast<void *>(outputWindow.window), (int)g.vk.hasSwapchain,
         (int)kEnableWsiSwapchain, (int)outputWindow.cpuProducerLocked);
    destroySwapchain();
    if (!kEnableWsiSwapchain) return false;
    if (!g.vk.hasSwapchain) return false;
    if (!outputWindow) return false;
    if (g.vk.instance == VK_NULL_HANDLE) return false;
    // Once the worker has produced any CPU buffer on this ANativeWindow
    // (overlay clear, CPU blit fallback, etc.) the BufferQueue is locked to
    // a CPU producer and vkCreateAndroidSurfaceKHR will return
    // VK_ERROR_NATIVE_WINDOW_IN_USE_KHR (-1000000001) on Mali / many other
    // drivers. Don't even attempt — failed surface creation has been observed
    // to correlate with framegen-side DEVICE_LOST on Mali-G57 (likely an
    // instance-level state corruption when the WSI driver path bails late).
    if (outputWindow.cpuProducerLocked) {
        LOGI("createSwapchain: skipping — window already bound to CPU producer this session");
        return false;
    }
    // Use the session-cached function pointer instead of volk's global. The
    // global gets clobbered to NULL when framegen's Instance::Instance()
    // calls volkLoadInstance() against its own surface-less VkInstance,
    // because that instance can't resolve vkCreateAndroidSurfaceKHR. The
    // session pointer was resolved against OUR instance at session-init time
    // and survives that overwrite.
    PFN_vkCreateAndroidSurfaceKHR pfnCreateSurface = g.vk.pfnCreateAndroidSurfaceKHR;
    if (pfnCreateSurface == nullptr) pfnCreateSurface = vkCreateAndroidSurfaceKHR;
    if (pfnCreateSurface == nullptr) {
        LOGW("vkCreateAndroidSurfaceKHR fn ptr is NULL — volk didn't load it");
        return false;
    }

    LOGI("createSwapchain: calling vkCreateAndroidSurfaceKHR");
    const VkAndroidSurfaceCreateInfoKHR sci{
        .sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR,
        .window = outputWindow.window,
    };
    const VkResult sres = pfnCreateSurface(g.vk.instance, &sci, nullptr, &g.swap.surface);
    if (sres != VK_SUCCESS) {
        // VK_ERROR_NATIVE_WINDOW_IN_USE_KHR means the ANativeWindow is locked
        // to a CPU producer (or another consumer). The state is sticky — no
        // amount of retrying on the same window will recover. Pin the taint
        // so subsequent createSwapchain calls bail at the early gate above
        // instead of repeating the same failed driver call (which on some
        // Mali / Adreno revisions can leave the instance in a tainted state
        // and induce a DEVICE_LOST on framegen's separate device).
        if (sres == VK_ERROR_NATIVE_WINDOW_IN_USE_KHR) {
            g.windowCpuProducerLocked = true;
            LOGW("vkCreateAndroidSurfaceKHR: window in use by CPU producer (rc=%d) — WSI disabled for this surface; using CPU blit",
                 (int)sres);
        } else {
            LOGW("vkCreateAndroidSurfaceKHR failed (rc=%d) — falling back to CPU blit", (int)sres);
        }
        g.swap.surface = VK_NULL_HANDLE;
        return false;
    }
    LOGI("createSwapchain: surface=0x%llx", log_handle_value(g.swap.surface));

    // Can our compute queue actually present on this surface?
    if (g.vk.pfnGetPhysicalDeviceSurfaceSupportKHR == nullptr ||
        g.vk.pfnGetPhysicalDeviceSurfaceCapabilitiesKHR == nullptr ||
        g.vk.pfnGetPhysicalDeviceSurfaceFormatsKHR == nullptr) {
        LOGW("createSwapchain: WSI instance function cache incomplete");
        destroySwapchain();
        return false;
    }

    VkBool32 canPresent = VK_FALSE;
    const VkResult suppr = g.vk.pfnGetPhysicalDeviceSurfaceSupportKHR(
        g.vk.physicalDevice, g.vk.computeFamilyIdx, g.swap.surface, &canPresent);
    LOGI("createSwapchain: surfaceSupport rc=%d canPresent=%d", (int)suppr, (int)canPresent);
    if (suppr != VK_SUCCESS || canPresent != VK_TRUE) {
        LOGW("compute queue family %u cannot present on this surface — fall back to CPU blit",
             g.vk.computeFamilyIdx);
        destroySwapchain();
        return false;
    }

    VkSurfaceCapabilitiesKHR caps{};
    if (g.vk.pfnGetPhysicalDeviceSurfaceCapabilitiesKHR(
            g.vk.physicalDevice, g.swap.surface, &caps) != VK_SUCCESS) {
        LOGW("vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed");
        destroySwapchain();
        return false;
    }

    // Format: prefer RGBA8 UNORM since that's what framegen outputs. Fall back
    // to whatever the driver offers if not present.
    uint32_t fmtCount = 0;
    g.vk.pfnGetPhysicalDeviceSurfaceFormatsKHR(g.vk.physicalDevice, g.swap.surface,
                                               &fmtCount, nullptr);
    std::vector<VkSurfaceFormatKHR> fmts(fmtCount);
    if (fmtCount > 0) {
        g.vk.pfnGetPhysicalDeviceSurfaceFormatsKHR(g.vk.physicalDevice, g.swap.surface,
                                                   &fmtCount, fmts.data());
    }
    VkSurfaceFormatKHR chosen{VK_FORMAT_R8G8B8A8_UNORM, VK_COLORSPACE_SRGB_NONLINEAR_KHR};
    bool haveChosen = false;
    for (const auto &f : fmts) {
        if (f.format == VK_FORMAT_R8G8B8A8_UNORM ||
            f.format == VK_FORMAT_R8G8B8A8_SRGB) {
            chosen = f;
            haveChosen = true;
            break;
        }
    }
    if (!haveChosen && !fmts.empty()) chosen = fmts.front();

    // Present mode: FIFO is the only guaranteed mode and is exactly what we
    // want — the pacing loop already emits frames at their target slots, and
    // FIFO gives us a vsync-bounded queue. MAILBOX would let frames drop,
    // which defeats the purpose of the generated-frame schedule.
    VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;

    // SurfaceView-backed windows on some OEM stacks report a rotated current
    // transform (most commonly ROTATE_90) even though the stream content and
    // the attached ANativeWindow dimensions are already landscape-correct.
    // Passing that transform through to the swapchain makes the compositor
    // rotate the presented image again, which shows up exactly as "90 degree
    // rotated and stretched". The legacy CPU blit path does not suffer from
    // this because ANativeWindow_lock writes directly into the consumer's
    // expected orientation. Until we have a fully verified WSI transform path
    // for the in-app SurfaceView case, fall back to CPU blit whenever the
    // surface asks for a non-identity transform.
    if (caps.currentTransform != VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) {
        LOGW("swapchain surface currentTransform=0x%x is non-identity — falling back to CPU blit",
             static_cast<unsigned>(caps.currentTransform));
        destroySwapchain();
        return false;
    }

    // Image count: 3 gives a comfortable buffer under FIFO (acquire can run
    // ahead by one while SurfaceFlinger holds the currently-displayed image).
    uint32_t imageCount = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && imageCount > caps.maxImageCount) {
        imageCount = caps.maxImageCount;
    }
    if (imageCount < 2) imageCount = 2;

    VkExtent2D extent = caps.currentExtent;
    if (extent.width == 0 || extent.width == UINT32_MAX) {
        extent.width = outputWindow.width > 0 ? outputWindow.width : 1920;
    }
    if (extent.height == 0 || extent.height == UINT32_MAX) {
        extent.height = outputWindow.height > 0 ? outputWindow.height : 1080;
    }

    // TRANSFER_DST is mandatory for vkCmdBlitImage into the swapchain images.
    // Some drivers require explicit opt-in via capabilities.supportedUsageFlags.
    if ((caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) == 0) {
        LOGW("swapchain surface does not advertise TRANSFER_DST usage — falling back to CPU blit");
        destroySwapchain();
        return false;
    }

    const VkSwapchainCreateInfoKHR sci2{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = g.swap.surface,
        .minImageCount = imageCount,
        .imageFormat = chosen.format,
        .imageColorSpace = chosen.colorSpace,
        .imageExtent = extent,
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = presentMode,
        .clipped = VK_TRUE,
    };
    LOGI("createSwapchain: vkCreateSwapchainKHR fmt=%d extent=%ux%u imageCount=%u",
         (int)chosen.format, extent.width, extent.height, imageCount);
    if (g.vk.fn.vkCreateSwapchainKHR == nullptr) {
        LOGW("vkCreateSwapchainKHR fn ptr is NULL");
        destroySwapchain();
        return false;
    }
    if (g.vk.fn.vkCreateSwapchainKHR(g.vk.device, &sci2, nullptr,
            &g.swap.swapchain) != VK_SUCCESS) {
        LOGW("vkCreateSwapchainKHR failed");
        destroySwapchain();
        return false;
    }
    LOGI("createSwapchain: swapchain=0x%llx", log_handle_value(g.swap.swapchain));

    uint32_t realCount = 0;
    g.vk.fn.vkGetSwapchainImagesKHR(g.vk.device, g.swap.swapchain, &realCount, nullptr);
    g.swap.images.resize(realCount);
    g.vk.fn.vkGetSwapchainImagesKHR(g.vk.device, g.swap.swapchain, &realCount,
                                    g.swap.images.data());

    // Semaphore pools:
    //   acquireSems: one per "in-flight frame" slot (we use realCount + 1)
    //   renderSems:  one per swapchain image (vkQueuePresent waits on this
    //                semaphore for the specific image we rendered to)
    g.swap.acquireSems.resize(realCount + 1, VK_NULL_HANDLE);
    g.swap.renderSems.resize(realCount, VK_NULL_HANDLE);
    const VkSemaphoreCreateInfo semInfo{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
    };
    for (auto &s : g.swap.acquireSems) {
        if (g.vk.fn.vkCreateSemaphore(g.vk.device, &semInfo, nullptr, &s) != VK_SUCCESS) {
            LOGW("vkCreateSemaphore(acquire) failed");
            destroySwapchain();
            return false;
        }
    }
    for (auto &s : g.swap.renderSems) {
        if (g.vk.fn.vkCreateSemaphore(g.vk.device, &semInfo, nullptr, &s) != VK_SUCCESS) {
            LOGW("vkCreateSemaphore(render) failed");
            destroySwapchain();
            return false;
        }
    }

    g.swap.extent = extent;
    g.swap.format = chosen.format;
    g.swap.acquireCursor = 0;
    g.swap.outOfDate = false;
    LOGI("Swapchain ready: %ux%u fmt=%d images=%u mode=FIFO",
         extent.width, extent.height, (int)chosen.format, realCount);
    return true;
}

// Blit `src` AHB-backed VkImage to the next swapchain image and present.
// Returns true on success. On VK_ERROR_OUT_OF_DATE_KHR or _SUBOPTIMAL_KHR the
// swapchain is marked dirty; the caller's next blit will recreate it.
bool blitOutputToSwapchain(const AhbImage &src) {
    if (g.swap.swapchain == VK_NULL_HANDLE) return false;
    if (src.image == VK_NULL_HANDLE) return false;
    if (g.swap.outOfDate) {
        if (!createSwapchain()) return false;
    }
    if (g.swap.acquireSems.empty()) return false;

    // Pick an acquire semaphore from the round-robin pool. Using a single
    // semaphore risks "semaphore already has a pending wait" on fast backs.
    VkSemaphore acquireSem = g.swap.acquireSems[g.swap.acquireCursor];
    g.swap.acquireCursor = (g.swap.acquireCursor + 1) % g.swap.acquireSems.size();

    uint32_t imageIdx = 0;
    const VkResult ar = g.vk.fn.vkAcquireNextImageKHR(g.vk.device, g.swap.swapchain,
        500ULL * 1'000'000ULL,  // 500 ms: generous — SurfaceFlinger normally returns in <16ms
        acquireSem, VK_NULL_HANDLE, &imageIdx);
    if (ar == VK_ERROR_OUT_OF_DATE_KHR) {
        g.swap.outOfDate = true;
        return false;
    }
    if (ar != VK_SUCCESS && ar != VK_SUBOPTIMAL_KHR) {
        LOGW("vkAcquireNextImageKHR returned %d", (int)ar);
        return false;
    }
    if (imageIdx >= g.swap.images.size()) {
        LOGW("vkAcquireNextImageKHR returned OOB index %u (size %zu)",
             imageIdx, g.swap.images.size());
        return false;
    }

    VkCommandBuffer cb = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    if (!acquireCommandRing(g.vk, cb, fence)) return false;
    const VkCommandBufferBeginInfo bi{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    g.vk.fn.vkBeginCommandBuffer(cb, &bi);

    // Source: AHB-backed image owned by framegen's device between uses.
    // Acquire for TRANSFER_READ, release back to EXTERNAL after blit.
    const uint32_t foreign = VK_QUEUE_FAMILY_EXTERNAL;
    VkImageMemoryBarrier srcAcquire{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = 0,
        .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .srcQueueFamilyIndex = foreign,
        .dstQueueFamilyIndex = g.vk.computeFamilyIdx,
        .image = src.image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    // Destination: swapchain image. Start UNDEFINED → TRANSFER_DST, blit,
    // then → PRESENT_SRC so SurfaceFlinger can pick it up.
    VkImageMemoryBarrier dstToTransfer{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = 0,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = g.swap.images[imageIdx],
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    VkImageMemoryBarrier pre[2] = {srcAcquire, dstToTransfer};
    g.vk.fn.vkCmdPipelineBarrier(cb,
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 0, nullptr, 0, nullptr, 2, pre);

    static std::atomic<bool> loggedBlitMode{false};
    if (!loggedBlitMode.exchange(true, std::memory_order_relaxed)) {
        LOGI("blitOutputToSwapchain: using vkCmdBlitImage path %ux%u -> %ux%u",
             src.extent.width, src.extent.height,
             g.swap.extent.width, g.swap.extent.height);
    }
    const VkImageBlit region{
        .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .srcOffsets = {{0, 0, 0}, {
            static_cast<int32_t>(src.extent.width),
            static_cast<int32_t>(src.extent.height), 1,
        }},
        .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .dstOffsets = {{0, 0, 0}, {
            static_cast<int32_t>(g.swap.extent.width),
            static_cast<int32_t>(g.swap.extent.height), 1,
        }},
    };
    g.vk.fn.vkCmdBlitImage(cb,
        src.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        g.swap.images[imageIdx], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        1, &region, VK_FILTER_LINEAR);

    VkImageMemoryBarrier srcRelease{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        .dstAccessMask = 0,
        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_GENERAL,
        .srcQueueFamilyIndex = g.vk.computeFamilyIdx,
        .dstQueueFamilyIndex = foreign,
        .image = src.image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    VkImageMemoryBarrier dstToPresent{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = 0,
        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = g.swap.images[imageIdx],
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    VkImageMemoryBarrier post[2] = {srcRelease, dstToPresent};
    g.vk.fn.vkCmdPipelineBarrier(cb,
        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
        0, 0, nullptr, 0, nullptr, 2, post);

    g.vk.fn.vkEndCommandBuffer(cb);

    VkSemaphore renderSem = g.swap.renderSems[imageIdx];
    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    const VkSubmitInfo si{
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &acquireSem,
        .pWaitDstStageMask = &waitStage,
        .commandBufferCount = 1,
        .pCommandBuffers = &cb,
        .signalSemaphoreCount = 1,
        .pSignalSemaphores = &renderSem,
    };
    if (g.vk.fn.vkQueueSubmit(g.vk.computeQueue, 1, &si, fence) != VK_SUCCESS) {
        LOGW("vkQueueSubmit(swapchain blit) failed");
        return false;
    }
    // Arm the ring fence manually — submitCommandRing would have done this
    // but we bypassed it to add the semaphore wait/signal pair.
    for (uint32_t i = 0; i < kCommandRingSize; ++i) {
        if (g.vk.ringFences[i] == fence) {
            g.vk.ringFenceArmed[i] = true;
            break;
        }
    }

    const VkPresentInfoKHR pi{
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &renderSem,
        .swapchainCount = 1,
        .pSwapchains = &g.swap.swapchain,
        .pImageIndices = &imageIdx,
    };
    const VkResult pr = g.vk.fn.vkQueuePresentKHR(g.vk.computeQueue, &pi);
    if (pr == VK_ERROR_OUT_OF_DATE_KHR || pr == VK_SUBOPTIMAL_KHR) {
        // Note for next pass — don't fall back this frame (we already posted).
        g.swap.outOfDate = true;
        recordOverlayPost();
    } else if (pr != VK_SUCCESS) {
        LOGW("vkQueuePresentKHR returned %d", (int)pr);
    } else {
        recordOverlayPost();
    }
    return true;
}

// Transition a freshly-created AHB-backed inSlot image UNDEFINED→GENERAL
// and release ownership to VK_QUEUE_FAMILY_EXTERNAL. This must be called once
// per inSlot after createAhbImage so that every subsequent copyAhbImage can
// acquire with oldLayout=GENERAL, preserving Mali AFRC state across frames.
void initInSlotImageLayout(VkImage image) {
    VkCommandBufferAllocateInfo cbai{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = g.vk.commandPool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1,
    };
    VkCommandBuffer cb = VK_NULL_HANDLE;
    if (g.vk.fn.vkAllocateCommandBuffers(g.vk.device, &cbai, &cb) != VK_SUCCESS) {
        LOGE("initInSlotImageLayout: vkAllocateCommandBuffers failed");
        return;
    }
    const VkCommandBufferBeginInfo bi{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    g.vk.fn.vkBeginCommandBuffer(cb, &bi);
    // Transition UNDEFINED→GENERAL and release to EXTERNAL in one barrier.
    const VkImageMemoryBarrier barrier{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = 0,
        .dstAccessMask = 0,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_GENERAL,
        .srcQueueFamilyIndex = g.vk.computeFamilyIdx,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL,
        .image = image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    g.vk.fn.vkCmdPipelineBarrier(cb,
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
        0, 0, nullptr, 0, nullptr, 1, &barrier);
    g.vk.fn.vkEndCommandBuffer(cb);
    const VkSubmitInfo si{
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1,
        .pCommandBuffers = &cb,
    };
    g.vk.fn.vkQueueSubmit(g.vk.computeQueue, 1, &si, VK_NULL_HANDLE);
    g.vk.fn.vkQueueWaitIdle(g.vk.computeQueue);
    g.vk.fn.vkFreeCommandBuffers(g.vk.device, g.vk.commandPool, 1, &cb);
    LOGI("initInSlotImageLayout: image=%p initialized to GENERAL/EXTERNAL", (void*)image);
}

// Copy `src` AhbImage into `dst` AhbImage on the compute queue using a
// transient command buffer. Both images are AHB-backed so layouts are
// EXTERNAL initially; we transition to TRANSFER_DST/SRC, copy, transition
// back to GENERAL so framegen can read them.
//
// Uses transient alloc+free per call rather than the session's CB ring:
// on Adreno the per-frame vkAllocateCommandBuffers/vkFreeCommandBuffers
// pair runs in single-digit microseconds, while vkResetCommandBuffer +
// vkWaitForFences (the ring path) was measurably slower in field testing.
bool copyAhbImage(const AhbImage &src, const AhbImage &dst, VkCommandBuffer* deferred = nullptr) {
    VkCommandBufferAllocateInfo cbai{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = g.vk.commandPool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1,
    };
    VkCommandBuffer cb = VK_NULL_HANDLE;
    if (g.vk.fn.vkAllocateCommandBuffers(g.vk.device, &cbai, &cb) != VK_SUCCESS) return false;

    const VkCommandBufferBeginInfo bi{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    g.vk.fn.vkBeginCommandBuffer(cb, &bi);

    // Per VK_ANDROID_external_memory_android_hardware_buffer: AHB-backed
    // images are conceptually owned by the FOREIGN_EXT queue family between
    // uses. Both src (just received from MediaProjection / ImageReader) and
    // dst (last touched by framegen on its own device) must be acquired from
    // FOREIGN_EXT before our compute queue can touch them — this is what
    // tells the driver "the foreign side is done writing, copy what's there".
    // Keep the Android-side session aligned with framegen's AHB import path:
    // both devices transfer ownership through the generic EXTERNAL family.
    const uint32_t foreign = VK_QUEUE_FAMILY_EXTERNAL;
    VkImageMemoryBarrier toSrc{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = 0,
        .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .srcQueueFamilyIndex = foreign,
        .dstQueueFamilyIndex = g.vk.computeFamilyIdx,
        .image = src.image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    VkImageMemoryBarrier toDst{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = 0,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_GENERAL,     // always GENERAL: set by initInSlotImageLayout and preserved by releaseDst
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = foreign,           // framegen had it last
        .dstQueueFamilyIndex = g.vk.computeFamilyIdx,
        .image = dst.image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    VkImageMemoryBarrier preBarriers[2] = {toSrc, toDst};
    g.vk.fn.vkCmdPipelineBarrier(cb,
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 0, nullptr, 0, nullptr, 2, preBarriers);

    const uint32_t w = std::min(src.extent.width,  dst.extent.width);
    const uint32_t h = std::min(src.extent.height, dst.extent.height);
    const VkImageCopy region{
        .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .srcOffset = {0, 0, 0},
        .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .dstOffset = {0, 0, 0},
        .extent = {w, h, 1},
    };
    g.vk.fn.vkCmdCopyImage(cb,
        src.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        dst.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        1, &region);

    // Release dst back to FOREIGN so framegen (on its own device) can acquire
    // it cleanly via its own image-memory-barrier. We also release the src
    // (we don't need it anymore — destroyAhbImage will tear down our VkImage
    // wrapper, but the AHB itself stays alive in the ImageReader's pool).
    VkImageMemoryBarrier releaseDst{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = 0,
        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_GENERAL,
        .srcQueueFamilyIndex = g.vk.computeFamilyIdx,
        .dstQueueFamilyIndex = foreign,
        .image = dst.image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    VkImageMemoryBarrier releaseSrc{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        .dstAccessMask = 0,
        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_GENERAL,
        .srcQueueFamilyIndex = g.vk.computeFamilyIdx,
        .dstQueueFamilyIndex = foreign,
        .image = src.image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    VkImageMemoryBarrier postBarriers[2] = {releaseDst, releaseSrc};
    g.vk.fn.vkCmdPipelineBarrier(cb,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
        0, 0, nullptr, 0, nullptr, 2, postBarriers);

    // Flush GPU L2 to DRAM before the CPU reads via AHardwareBuffer_lock.
    // Mali-G77 does not automatically flush the L2 on vkQueueWaitIdle, so
    // AHardwareBuffer_lock(fence=-1) reads stale zeroes without this barrier.
    const VkMemoryBarrier hostFlush{
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
    };
    g.vk.fn.vkCmdPipelineBarrier(cb,
        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
        0, 1, &hostFlush, 0, nullptr, 0, nullptr);

    g.vk.fn.vkEndCommandBuffer(cb);

    if (g.copyFence == VK_NULL_HANDLE) {
        const VkFenceCreateInfo fci{.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (g.vk.fn.vkCreateFence(g.vk.device, &fci, nullptr, &g.copyFence) != VK_SUCCESS) {
            g.vk.fn.vkFreeCommandBuffers(g.vk.device, g.vk.commandPool, 1, &cb);
            return false;
        }
    } else {
        g.vk.fn.vkResetFences(g.vk.device, 1, &g.copyFence);
    }

    const VkSubmitInfo si{
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1,
        .pCommandBuffers = &cb,
    };
    const VkResult qsr = g.vk.fn.vkQueueSubmit(g.vk.computeQueue, 1, &si, g.copyFence);
    if (qsr != VK_SUCCESS) {
        LOGE("copyAhbImage vkQueueSubmit failed: %d dst=%ux%u", (int)qsr,
             dst.extent.width, dst.extent.height);
        g.vk.fn.vkFreeCommandBuffers(g.vk.device, g.vk.commandPool, 1, &cb);
        return false;
    }
    if (deferred) {
        *deferred = cb;
        return true;
    }
    g.vk.fn.vkWaitForFences(g.vk.device, 1, &g.copyFence, VK_TRUE, UINT64_MAX);
    g.vk.fn.vkFreeCommandBuffers(g.vk.device, g.vk.commandPool, 1, &cb);
    return true;
}

// A 4.0 dispatch samples just the current input. Its history is private to
// the model, so the other input can be filled once the presenter is done
// with it. Keep the decoder lease even if the FIFO evicts this entry.
struct InputCopy {
    AhbImage image{};
    VkCommandBuffer command{};
    std::shared_ptr<AHardwareBuffer> lease;
    int slot = -1;

    void retire() {
        if (command) {
            g.vk.fn.vkWaitForFences(g.vk.device, 1, &g.copyFence, VK_TRUE, UINT64_MAX);
            g.vk.fn.vkFreeCommandBuffers(g.vk.device, g.vk.commandPool, 1, &command);
            command = VK_NULL_HANDLE;
        }
        destroyAhbImage(g.vk, image);
        lease.reset();
    }

    ~InputCopy() { retire(); }

    // Called under g.mu. No waiting for input, a busy presentation slot,
    // or the transfer fence. The worker already retired the previous copy
    // and won't touch the command pool/queue until it reclaims this object.
    void prepareFront() {
        if (command || g.pending.empty()) return;
        const auto &next = g.pending.front();
        if (next.timing.intervalNs < 16'000'000 || next.timing.intervalNs > 17'000'000 ||
            g.outputMultiplier.load(std::memory_order_relaxed) < 2 ||
            g.bypass.load(std::memory_order_relaxed)) return;
        {
            std::lock_guard<std::mutex> lock(g.blitMu);
            if (g.blitSlotBusy[slot]) return;
        }
        if (importAhbImage(g.vk, next.ahb.get(), image) != kOk) return;
        if (copyAhbImage(image, g.inSlot[slot], &command))
            lease = next.ahb;
        else
            destroyAhbImage(g.vk, image);
    }
};

bool blitAhbImageGpu(const AhbImage &src, const AhbImage &dst) {
    if (src.image == VK_NULL_HANDLE || dst.image == VK_NULL_HANDLE) return false;
    VkCommandBufferAllocateInfo cbai{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = g.vk.commandPool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1,
    };
    VkCommandBuffer cb = VK_NULL_HANDLE;
    if (g.vk.fn.vkAllocateCommandBuffers(g.vk.device, &cbai, &cb) != VK_SUCCESS) return false;

    const VkCommandBufferBeginInfo bi{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    g.vk.fn.vkBeginCommandBuffer(cb, &bi);

    const uint32_t foreign = VK_QUEUE_FAMILY_EXTERNAL;
    VkImageMemoryBarrier toSrc{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = 0,
        .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .srcQueueFamilyIndex = foreign,
        .dstQueueFamilyIndex = g.vk.computeFamilyIdx,
        .image = src.image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    VkImageMemoryBarrier toDst{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = 0,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = foreign,
        .dstQueueFamilyIndex = g.vk.computeFamilyIdx,
        .image = dst.image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    VkImageMemoryBarrier preBarriers[2] = {toSrc, toDst};
    g.vk.fn.vkCmdPipelineBarrier(cb,
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 0, nullptr, 0, nullptr, 2, preBarriers);

    const VkImageBlit region{
        .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .srcOffsets = {{0, 0, 0}, {
            static_cast<int32_t>(src.extent.width),
            static_cast<int32_t>(src.extent.height),
            1,
        }},
        .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .dstOffsets = {{0, 0, 0}, {
            static_cast<int32_t>(dst.extent.width),
            static_cast<int32_t>(dst.extent.height),
            1,
        }},
    };
    g.vk.fn.vkCmdBlitImage(cb,
        src.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        dst.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        1, &region, VK_FILTER_LINEAR);

    VkImageMemoryBarrier releaseSrc{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        .dstAccessMask = 0,
        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_GENERAL,
        .srcQueueFamilyIndex = g.vk.computeFamilyIdx,
        .dstQueueFamilyIndex = foreign,
        .image = src.image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    VkImageMemoryBarrier releaseDst{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_GENERAL,
        .srcQueueFamilyIndex = g.vk.computeFamilyIdx,
        .dstQueueFamilyIndex = foreign,
        .image = dst.image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    VkImageMemoryBarrier postBarriers[2] = {releaseSrc, releaseDst};
    g.vk.fn.vkCmdPipelineBarrier(cb,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
        0, 0, nullptr, 0, nullptr, 2, postBarriers);

    g.vk.fn.vkEndCommandBuffer(cb);
    const VkSubmitInfo si{
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1,
        .pCommandBuffers = &cb,
    };
    const bool ok = g.vk.fn.vkQueueSubmit(g.vk.computeQueue, 1, &si, VK_NULL_HANDLE) == VK_SUCCESS;
    if (ok) g.vk.fn.vkQueueWaitIdle(g.vk.computeQueue);
    g.vk.fn.vkFreeCommandBuffers(g.vk.device, g.vk.commandPool, 1, &cb);
    return ok;
}

bool ensureGpuPostImage(uint32_t width, uint32_t height) {
    if (g.gpuPostImage.ahb != nullptr &&
            g.gpuPostImage.extent.width == width &&
            g.gpuPostImage.extent.height == height) {
        return true;
    }
    destroyAhbImage(g.vk, g.gpuPostImage);
    const int rc = createAhbImage(g.vk, width, height, VK_FORMAT_R8G8B8A8_UNORM,
                                  g.gpuPostImage);
    if (rc != kOk) {
        LOGW("GPU post-process intermediate allocation failed rc=%d size=%ux%u",
             rc, width, height);
        return false;
    }
    return true;
}

bool processRealFrameIntoSlot(const AhbImage &src, const AhbImage &dst) {
    if (!gpuWantsPreLsfg()) {
        return copyAhbImage(src, dst);
    }
    noteGpuShaderPassPending();
    const GpuPostProcessConfig gpuCfg{
        .method = g.gpuMethod,
        .sharpness = g.gpuSharpness,
        .strength = g.gpuStrength,
    };
    if (g.gpuPost.process(g.vk, src, dst, gpuCfg)) {
        return true;
    }
    LOGW("GPU pre-LSFG processing failed; falling back to Vulkan linear blit");
    if (blitAhbImageGpu(src, dst)) {
        return true;
    }
    LOGW("GPU pre-LSFG fallback failed; falling back to raw copy");
    return copyAhbImage(src, dst);
}

bool createFramegenContext(const RenderLoopConfig &cfg) {
    if (g.inSlot[0].ahb == nullptr || g.inSlot[1].ahb == nullptr) {
        LOGE("Input AhbImages have no AHB pointer");
        return false;
    }
    std::vector<AHardwareBuffer*> outAhbs;
    outAhbs.reserve(g.outputs.size());
    for (auto &o : g.outputs) {
        if (o.ahb == nullptr) {
            LOGE("Output AhbImage missing AHB pointer");
            return false;
        }
        outAhbs.push_back(o.ahb);
    }

    if (g.hdr) return false;
    std::array<VkImage, 6> targets{};
    if (g.outputs.empty() || g.outputs.size() > targets.size()) return false;
    for (size_t i = 0; i < g.outputs.size(); ++i) targets[i] = g.outputs[i].image;
    auto adapter = std::make_unique<Lsfg4Adapter>();
    if (!adapter->init(g.vk.physicalDevice, g.vk.device, g.vk.computeQueue, g.vk.computeFamilyIdx,
                       cfg.vulkanDll, cfg.cacheDir, g.inSlot[0].extent, g.inSlot[0].image, g.inSlot[1].image,
                       targets.data(), outAhbs.data(), g.outputs.size(),
                       g.flowScale, cfg.pyramidMode, selectedMixed, &selectedTiled,
                       cfg.legacy, cfg.classic, cfg.flowScale < 1.0f, cfg.edgeGuard,
                       initError, sizeof(initError))) return false;
    g.adapter = std::move(adapter);
    return true;
}

// Output blit. Has two paths:
//
//  1. GPU fast path (WSI): vkCmdBlitImage from the output AHB's VkImage
//     straight into the next swapchain image, then vkQueuePresentKHR. Zero
//     CPU touch of the pixel data. Used when the swapchain is live AND no
//     CPU post-process stage is active (NPU/CPU filters mutate pixels
//     on CPU and need the lock path). Saves ~3-5 ms/blit at 1080p.
//
//  2. CPU path (legacy): AHardwareBuffer_lock(CPU_READ) on the output,
//     ANativeWindow_lock on the window's next buffer, memcpy rows, post.
//     Still used when WSI is unavailable OR NPU/CPU post is on.
//
// GPU post-process (when enabled) runs into g.gpuPostImage via a compute
// shader first, then THAT AHB goes through either path above.
void blitOutputToWindow(const AhbImage &out, bool allowGpuPost = true) {
    if (out.ahb == nullptr) return;

    OutputWindowSnapshot outputWindow = acquireOutputWindowSnapshot();
    if (!outputWindow) return;

    if (allowGpuPost && gpuWantsPostLsfg()) {
        noteGpuShaderPassPending();
        const uint32_t scaledW = std::max<uint32_t>(
            1, static_cast<uint32_t>(std::lround(out.extent.width * g.gpuUpscaleFactor)));
        const uint32_t scaledH = std::max<uint32_t>(
            1, static_cast<uint32_t>(std::lround(out.extent.height * g.gpuUpscaleFactor)));
        const GpuPostProcessConfig gpuCfg{
            .method = g.gpuMethod,
            .sharpness = g.gpuSharpness,
            .strength = g.gpuStrength,
        };
        if (ensureGpuPostImage(scaledW, scaledH) &&
                g.gpuPost.process(g.vk, out, g.gpuPostImage, gpuCfg)) {
            blitOutputToWindow(g.gpuPostImage, false);
            return;
        }
        LOGW("GPU post-process failed; falling back to direct overlay blit");
    }

    // WSI fast path: skip the CPU lock/memcpy entirely. Only viable when no
    // CPU-side post-process is active (NPU or CPU filters need to read and
    // mutate pixels through ANativeWindow_lock, which can't coexist with a
    // Vulkan swapchain on the same surface).
    //
    // Build the swapchain lazily on first use — at initContext time the
    // overlay's Surface is still owned by the mirror VirtualDisplay, but by
    // the time blitOutputToWindow runs the VD has been retargeted to the
    // ImageReader by setLsfgMode and the Surface is free.
    const bool cpuPostActive = g.npuPostProcessing || g.cpuPostProcessing;
    if (kEnableWsiSwapchain && !cpuPostActive && g.vk.hasSwapchain
            && !g.swap.disabledForSession) {
        if (g.swap.swapchain == VK_NULL_HANDLE) {
            if (!createSwapchain()) {
                // Mark disabled so subsequent blits don't spin on the
                // failed creation path; use CPU blit for the rest of the
                // session.
                g.swap.disabledForSession = true;
                LOGI("WSI blit unavailable on this surface — using CPU blit for session");
            }
        }
        if (g.swap.swapchain != VK_NULL_HANDLE) {
            if (blitOutputToSwapchain(out)) return;
            // On OUT_OF_DATE we marked swap.outOfDate; next frame triggers
            // the recreate above. No need to fall through — the missed frame
            // costs 16 ms at worst, and forcing a CPU lock now would conflict
            // with the pending-destroy swapchain.
            return;
        }
    }

    const uint32_t npuScale = g.npuPostProcessing && g.npuUpscaleFactor == 2
        ? 2U
        : 1U;
    const uint32_t targetW = out.extent.width * npuScale;
    const uint32_t targetH = out.extent.height * npuScale;
    // Only call setBuffersGeometry when parameters actually change.  On some
    // drivers (MediaTek, certain Mali) calling it on every blit triggers a
    // SurfaceTexture buffer-queue reconfiguration even when nothing changed,
    // which discards already-queued frames and leaves the overlay frozen on
    // the first successfully displayed buffer.
    if (targetW != g.winGeomW || targetH != g.winGeomH || g.winGeomFmt != WINDOW_FORMAT_RGBA_8888) {
        ANativeWindow_setBuffersGeometry(outputWindow.window,
            static_cast<int32_t>(targetW),
            static_cast<int32_t>(targetH),
            WINDOW_FORMAT_RGBA_8888);
        g.winGeomW   = targetW;
        g.winGeomH   = targetH;
        g.winGeomFmt = WINDOW_FORMAT_RGBA_8888;
        LOGI("blitOutputToWindow: setBuffersGeometry %ux%u fmt=RGBA8888", targetW, targetH);
    }

    // Synchronization is handled by the producer side before calling into this
    // blit path:
    // - generated outputs: per-pass completion fences on the LSFG device
    // - raw current frame: copyAhbImage() waits for the transfer queue submit
    // Doing an extra vkDeviceWaitIdle() here stalls the whole Android-side
    // Vulkan session on every posted frame and injects visible pacing jitter.

    AHardwareBuffer_Desc desc{};
    AHardwareBuffer_describe(out.ahb, &desc);

    void *srcPtr = nullptr;
    if (AHardwareBuffer_lock(out.ahb,
            AHARDWAREBUFFER_USAGE_CPU_READ_RARELY,
            -1, nullptr, &srcPtr) != 0 || srcPtr == nullptr) {
        LOGW("AHardwareBuffer_lock(read) failed on output");
        return;
    }
    const uint32_t srcStrideBytes = desc.stride * 4;  // RGBA8888

    const uint32_t blitIdx = g.blitLogCount.fetch_add(1, std::memory_order_relaxed);
    const bool needStats = !g.lumaGateOpen || blitIdx < 30;
    uint32_t avgLuma = 0;
    uint32_t avgAlpha = 255;
    if (needStats) {
        // Sample luma only while the dark-frame gate is still active or while
        // we're in the initial debug window. Once the gate has opened, doing
        // this on every frame just burns CPU in the hottest path.
        uint64_t lumaSum = 0;
        uint64_t alphaSum = 0;
        uint32_t samples = 0;
        const auto *srcBytes = static_cast<const uint8_t *>(srcPtr);
        const uint32_t sW = std::min<uint32_t>(desc.width, 32);
        const uint32_t sH = std::min<uint32_t>(desc.height, 18);
        for (uint32_t sy = 0; sy < sH; ++sy) {
            const uint32_t y = sH > 1 ? (sy * (desc.height - 1)) / (sH - 1) : 0;
            for (uint32_t sx = 0; sx < sW; ++sx) {
                const uint32_t x = sW > 1 ? (sx * (desc.width - 1)) / (sW - 1) : 0;
                const uint8_t *p = srcBytes + y * srcStrideBytes + x * 4;
                lumaSum  += (77u * p[0] + 150u * p[1] + 29u * p[2]) >> 8u;
                alphaSum += p[3];
                ++samples;
            }
        }
        if (samples > 0) {
            avgLuma = static_cast<uint32_t>(lumaSum / samples);
            avgAlpha = static_cast<uint32_t>(alphaSum / samples);
        }
    }

    if (blitIdx < 30) {
        LOGI("blit #%u src=%ux%u stride=%u avgLuma=%u avgAlpha=%u outWindow=%ux%u",
             blitIdx + 1, desc.width, desc.height, desc.stride,
             avgLuma, avgAlpha, outputWindow.width, outputWindow.height);
    }

    // Feedback-loop gate: if setSkipScreenshot failed, MediaProjection captures
    // our overlay (opaque dark) instead of the game, locking avgLuma near zero.
    // Keep the overlay transparent (skip the blit) until a bright frame proves
    // we are seeing real game content. Once luma>=18 arrives the gate latches
    // open for the session so dark in-game scenes (fade-to-black, cutscenes,
    // night-mode camera apps) still get LSFG.
    //
    // The threshold was originally 30 — that's too tight for camera/photography
    // apps and dark games (e.g. com.ktzevani.nativecameravulkan averages ~25-29
    // on real content), causing the user to see ~1s of black overlay before the
    // gate opens. A real feedback loop pins luma to 0-5; anything above ~10 is
    // already dim-but-real game content and safe to forward. 18 is a comfortable
    // safety margin that still rejects the dark feedback signal.
    //
    // Additionally: force-open after 120 consecutive dark frames (~2s) regardless
    // of luma. If the user's screenshot exclusion is broken AND the game is
    // genuinely dark, holding the overlay transparent forever is worse than a
    // brief feedback flash that lets them see the game and toggle the overlay
    // off. Without this escape hatch, very dark legitimate content (true
    // black-on-black scenes) would wedge the overlay forever.
    constexpr uint32_t kLumaGateOpenThreshold = 18;
    constexpr uint32_t kLumaGateForceOpenAfter = 120;
    if (!g.lumaGateOpen) {
        if (avgLuma >= kLumaGateOpenThreshold) {
            g.lumaGateOpen = true;
            LOGI("blitOutputToWindow: luma gate opened after %u dark frames (luma=%u)",
                 g.lumaGateDarkCount, avgLuma);
        } else if (g.lumaGateDarkCount >= kLumaGateForceOpenAfter) {
            g.lumaGateOpen = true;
            LOGW("blitOutputToWindow: luma gate force-opened after %u dark frames (luma=%u) — content may be very dim or feedback loop",
                 g.lumaGateDarkCount, avgLuma);
        } else {
            ++g.lumaGateDarkCount;
            if (g.lumaGateDarkCount <= 5u || g.lumaGateDarkCount % 300u == 0u) {
                LOGI("blitOutputToWindow: dark frame suppressed (luma=%u count=%u) — overlay transparent",
                     avgLuma, g.lumaGateDarkCount);
            }
            AHardwareBuffer_unlock(out.ahb, nullptr);
            return; // keep overlay transparent — suppress dark feedback frame
        }
    }

    ANativeWindow_Buffer dst{};
    if (ANativeWindow_lock(outputWindow.window, &dst, nullptr) != 0) {
        AHardwareBuffer_unlock(out.ahb, nullptr);
        LOGW("ANativeWindow_lock failed");
        return;
    }
    // The window is now (and stays) bound to a CPU producer for this session.
    // Pre-pin the taint so the next createSwapchain attempt bails fast.
    g.windowCpuProducerLocked = true;
    const uint32_t dstStrideBytes = static_cast<uint32_t>(dst.stride) * 4;

    auto *src = static_cast<const uint8_t *>(srcPtr);
    auto *dest = static_cast<uint8_t *>(dst.bits);
    if (gpuWantsPostLsfg()) {
        noteGpuShaderPassPending();
    }
    bool npuPosted = false;
    uint32_t producedW = desc.width;
    uint32_t producedH = desc.height;
    if (g.npuPostProcessing) {
        const NnapiPostProcessConfig postCfg{
            .preset = static_cast<NpuPreset>(g.npuPreset),
            .upscaleFactor = g.npuUpscaleFactor,
            .amount = g.npuAmount,
            .radius = g.npuRadius,
            .threshold = g.npuThreshold,
            .fp16 = g.npuFp16,
        };
        // configure() returns true only when a graph is compiled on a
        // dedicated NPU. If it returns false we treat this frame as no-op
        // for the NPU stage — but we don't disable the whole category
        // unless processRgba8888 actually fails.
        if (g.npuPost.configure(desc.width, desc.height, postCfg) &&
                g.npuPost.outputWidth() <= static_cast<uint32_t>(dst.width) &&
                g.npuPost.outputHeight() <= static_cast<uint32_t>(dst.height)) {
            npuPosted = g.npuPost.processRgba8888(src, srcStrideBytes, dest, dstStrideBytes);
            if (npuPosted) {
                producedW = g.npuPost.outputWidth();
                producedH = g.npuPost.outputHeight();
            }
        }
        if (!npuPosted && static_cast<NpuPreset>(g.npuPreset) != NpuPreset::OFF) {
            LOGW("NPU post-process failed; disabling NPU category for this session");
            g.npuPostProcessing = false;
            g.npuPost.reset();
        }
    }

    if (!npuPosted) {
        const uint32_t dstStridePixels = static_cast<uint32_t>(dst.stride);
        const uint32_t copyPixels = std::min(
            std::min<uint32_t>(desc.width, desc.stride),
            std::min<uint32_t>(static_cast<uint32_t>(dst.width), dstStridePixels));
        const uint32_t copyRows = std::min<uint32_t>(desc.height, static_cast<uint32_t>(dst.height));
        if (copyPixels == 0 || copyRows == 0) {
            LOGW("blitOutputToWindow: empty copy region src=%ux%u stride=%u dst=%dx%d stride=%d",
                 desc.width, desc.height, desc.stride,
                 dst.width, dst.height, dst.stride);
            ANativeWindow_unlockAndPost(outputWindow.window);
            AHardwareBuffer_unlock(out.ahb, nullptr);
            return;
        }
        const bool canMemcpyFast = avgAlpha >= 250u;
        const size_t copyBytesPerRow = static_cast<size_t>(copyPixels) * 4u;
        if (canMemcpyFast && srcStrideBytes == dstStrideBytes && copyBytesPerRow == srcStrideBytes) {
            memcpy(dest, src, static_cast<size_t>(copyRows) * copyBytesPerRow);
        } else {
            for (uint32_t y = 0; y < copyRows; ++y) {
                uint8_t *dstRowBytes = dest + static_cast<size_t>(y) * dstStrideBytes;
                const uint8_t *srcRowBytes = src + static_cast<size_t>(y) * srcStrideBytes;
                if (canMemcpyFast) {
                    memcpy(dstRowBytes, srcRowBytes, copyBytesPerRow);
                } else {
                    const uint32_t *sRow = reinterpret_cast<const uint32_t *>(srcRowBytes);
                    uint32_t *dRow = reinterpret_cast<uint32_t *>(dstRowBytes);
                    for (uint32_t x = 0; x < copyPixels; ++x) {
                        dRow[x] = sRow[x] | 0xFF000000u;
                    }
                }
            }
        }
        producedW = copyPixels;
        producedH = copyRows;
    }

    // CPU post-process runs on the destination in-place. Scoped to the
    // region we've actually written so we never read past the blit area.
    if (g.cpuPostProcessing) {
        const CpuPostProcessConfig cpuCfg{
            .preset = static_cast<CpuPreset>(g.cpuPreset),
            .strength = g.cpuStrength,
            .saturation = g.cpuSaturation,
            .vibrance = g.cpuVibrance,
            .vignette = g.cpuVignette,
        };
        const bool active = g.cpuPost.configure(producedW, producedH, cpuCfg);
        if (active) {
            g.cpuPost.process(dest, dstStrideBytes, dest, dstStrideBytes,
                              producedW, producedH);
        }
    }

    const int postResult = ANativeWindow_unlockAndPost(outputWindow.window);
    if (postResult != 0) {
        LOGW("ANativeWindow_unlockAndPost failed: %d (blit will not appear)", postResult);
    }
    AHardwareBuffer_unlock(out.ahb, nullptr);
    // Count this as an overlay post (ground truth for HUD total-fps metric
    // and for the pacing graph's frame-interval samples).
    recordOverlayPost();
}

struct AdpfHintSession {
    using GetManagerFn = void* (*)();
    using CreateSessionFn = void* (*)(void*, const int32_t*, size_t, int64_t);
    using ReportWorkFn = int (*)(void*, int64_t);
    using CloseSessionFn = void (*)(void*);

    void* dl = nullptr;
    void* session = nullptr;
    ReportWorkFn reportFn = nullptr;
    CloseSessionFn closeFn = nullptr;

    void init(int64_t targetDurationNs) {
        dl = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
        if (!dl) return;
        auto getMgr = reinterpret_cast<GetManagerFn>(dlsym(dl, "APerformanceHint_getManager"));
        auto createSess = reinterpret_cast<CreateSessionFn>(dlsym(dl, "APerformanceHint_createSession"));
        reportFn = reinterpret_cast<ReportWorkFn>(dlsym(dl, "APerformanceHint_reportActualWorkDuration"));
        closeFn = reinterpret_cast<CloseSessionFn>(dlsym(dl, "APerformanceHint_closeSession"));
        if (!getMgr || !createSess || !reportFn || !closeFn) {
            close();
            return;
        }
        void* mgr = getMgr();
        if (!mgr) {
            close();
            return;
        }
        const int32_t tid = static_cast<int32_t>(syscall(SYS_gettid));
        session = createSess(mgr, &tid, 1, targetDurationNs);
        if (!session) {
            close();
        } else {
            LOGW("ADPF PerformanceHint session active for tid=%d target=%.2fms",
                 tid, targetDurationNs / 1'000'000.0);
        }
    }

    void report(int64_t actualWorkNs) {
        if (session && reportFn && actualWorkNs > 0) {
            reportFn(session, actualWorkNs);
        }
    }

    void close() {
        if (session && closeFn) {
            closeFn(session);
        }
        session = nullptr;
        reportFn = nullptr;
        closeFn = nullptr;
        if (dl) {
            dlclose(dl);
            dl = nullptr;
        }
    }
};

void blitThreadFunc() {
    State::Clock::time_point lastRealStart{};
    PresentationClock clock{};
    while (true) {
        State::BlitJob job{};
        {
            std::unique_lock<std::mutex> lock(g.blitMu);
            g.blitCv.wait(lock, [] { return g.stopRequested.load(std::memory_order_acquire) || g.pendingBlit.valid; });
            // Drain an already queued job before exit: the worker may still
            // be waiting for its slot to be released during a mode switch.
            if (g.stopRequested.load(std::memory_order_acquire) && !g.pendingBlit.valid) {
                return;
            }
            job = g.pendingBlit;
            g.pendingBlit.valid = false;
        }

        int64_t blitWorkNs = 0;
        auto runBlit = [&blitWorkNs](const AhbImage &out) {
            const auto t0 = State::Clock::now();
            blitOutputToWindow(out);
            const auto t1 = State::Clock::now();
            blitWorkNs += std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
        };

        auto releaseOutputs = []() {
            std::lock_guard<std::mutex> lock(g.blitMu);
            if (g.blitOutputsBusy) {
                g.blitOutputsBusy = false;
                g.blitDoneCv.notify_all();
            }
        };

        using ns = std::chrono::nanoseconds;
        const auto interval = std::chrono::duration_cast<ns>(job.captureInterval).count();
        if (!job.sharedClock) clock = {};
        auto pace = [&] {
            const auto now = State::Clock::now();
            const auto at = clock.deadline(std::chrono::duration_cast<ns>(now.time_since_epoch()).count(),
                                           job.fractionalStepNs, interval);
            const auto deadline = State::Clock::time_point(ns(at));
            if (deadline > now) std::this_thread::sleep_until(deadline);
            clock.posted(std::chrono::duration_cast<ns>(State::Clock::now().time_since_epoch()).count());
        };
        if (job.outputCount > 0) {
            // Include queue time. Never burst overdue predictions in front of
            // the real frame. Start with the newest still-useful slot.
            const auto realDeadline = job.queuedAt + job.captureInterval;
            // Slot count and tick were chosen together at dispatch.
            // A refresh change can't invalidate an already submitted pair.
            const int slots = static_cast<int>(job.outputCount) + 1;
            const auto step = job.fractionalStepNs > 0 ? ns(job.fractionalStepNs)
                                                       : job.captureInterval / slots;
            for (size_t i = 0; i < job.outputCount; ++i) {
                // The worker publishes the job after fence 0. Later passes
                // may still be writing. Even on shutdown drain the last
                // fence before touching the real frame or releasing slots.
                if (i != 0) {
                    std::unique_lock<std::mutex> lock(g.blitMu);
                    g.blitCv.wait(lock, [i] { return g.readyOutputs > i || g.outputFailed; });
                    if (g.outputFailed) break;
                }
                const auto now = State::Clock::now();
                const auto elapsed = std::chrono::duration_cast<ns>(now - job.queuedAt).count();
                const bool stale = job.sharedClock ? elapsed >= 2 * interval
                        : expiredSlot(elapsed, interval, static_cast<int64_t>(i), slots - 1);
                if (stale
                        || g.stopRequested.load(std::memory_order_acquire)) {
                    clock = {};
                    g.expiredFrames.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                if (job.sharedClock) pace();
                runBlit(g.outputs[job.firstOutput + i]);
                g.generatedFrames.fetch_add(1, std::memory_order_relaxed);
                if (i + 1 == job.outputCount) releaseOutputs();
                if (job.sharedClock) continue;
                const auto deadline = std::min(realDeadline, now + step);
                if (deadline > State::Clock::now()) {
                    sleepUntilVsyncAligned(now, deadline, realDeadline);
                }
            }
        }
        // The next dispatch may overwrite the intermediate outputs while we
        // post the real frame. Its input slot stays busy until the post finishes.
        releaseOutputs();
        if (!job.sharedClock && !job.outputCount && job.fractionalStepNs > 0) {
            // At 60 -> 90 a history-only pass can finish almost immediately
            // after the preceding midpoint pair. Don't post both originals
            // to the same refresh or defer an original past the next input.
            const auto next = lastRealStart + std::chrono::nanoseconds(job.fractionalStepNs);
            std::this_thread::sleep_until(std::min(next, job.queuedAt + job.captureInterval));
        }
        if (job.sharedClock && (!job.outputCount || clock.tick) &&
            !g.stopRequested.load(std::memory_order_acquire)) pace();
        lastRealStart = State::Clock::now();
        runBlit(g.inSlot[job.newSlot]);

        g.lastBlitWorkNs.store(blitWorkNs, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lock(g.blitMu);
            g.blitOutputsBusy = false;
            g.blitSlotBusy[job.newSlot] = false;
            g.blitBusy = false;
            g.blitDoneCv.notify_all();
        }
    }
}

void workerThread() {
    AdpfHintSession adpf;
    adpf.init(8'333'333L);
    FrameTiming previous{};
    bool needHistory = true;
    uint64_t gapCount = 0;

    // EMA-smoothed capture interval. A single static clamp cannot serve both
    // slow sources (2 fps gif → want ~500 ms paced) and fast sources (60 fps
    // with noisy timestamps → must not let a spike turn into a 500 ms sleep).
    // So we track a moving average and derive a dynamic ceiling (2× EMA). A
    // ratio-based outlier detector skips EMA updates on spikes but still caps
    // them to the current dynamic max; if outliers persist (genuine source
    // regime change) we reset and re-converge.
    double emaNs = 0.0;
    bool emaInit = false;
    int consecutiveOutliers = 0;

    // ---- Frame-time profiling ------------------------------------------------
    //
    // Rolling accumulators over a 60-frame window. The 4 segments are:
    //   copy     — importAhbImage + processRealFrameIntoSlot (input prep)
    //   present  — LSFG4 submit (framegen submit; usually <1 ms)
    //   waitIdle — host time waiting on all submitted output fences
    //   blit     — output blit loop (CPU memcpy + ANativeWindow_unlockAndPost,
    //              one per generated + real frame)
    //   total    — frameWorkStartedAt to last fence and blit job handoff
    // pacing sleep_until() time is intentionally NOT included — that's the
    // worker idling on purpose to honor the next vsync, not work.
    struct ProfileAccum {
        int64_t copyNs    = 0;
        int64_t presentNs = 0;
        int64_t waitIdleNs= 0;
        int64_t firstReadyNs = 0;
        int64_t blitNs    = 0;
        int64_t totalNs   = 0;
        int64_t queueNs   = 0;
        int64_t captureToDisplayNs = 0;
        uint32_t blitCount = 0;
        uint32_t lateMidpoints = 0;
        uint32_t lateHistory = 0;
        uint32_t earlyCopies = 0;
        uint32_t paced = 0;
        uint32_t clockPairs = 0;
        uint32_t samples  = 0;
    } prof{};
    constexpr uint32_t kProfileWindow = 60;
    int profileFactor = 0;
    int64_t profileInterval = 0;
    PresentationBudget budget{0};
    DisplayCadence cadence{};
    PairCost cost{};
    InputCopy input;

    // The original LSFG capture app clears the overlay before MediaProjection
    // starts consuming it, to avoid a feedback loop from stale overlay pixels.
    // PeaSyo does not capture its own display; it feeds decoded stream frames
    // into LSFG directly. So the clear is unnecessary here, and on WSI sessions
    // it is actively harmful because the first ANativeWindow_lock permanently
    // binds the BufferQueue to a CPU producer, disabling the swapchain fast
    // path for the rest of the session.
    OutputWindowSnapshot startupOutputWindow = acquireOutputWindowSnapshot();
    const bool shouldCpuClearOutput =
        startupOutputWindow &&
        (!kEnableWsiSwapchain || g.npuPostProcessing || g.cpuPostProcessing || !g.vk.hasSwapchain);
    if (shouldCpuClearOutput) {
        ANativeWindow_setBuffersGeometry(startupOutputWindow.window,
            static_cast<int32_t>(startupOutputWindow.width),
            static_cast<int32_t>(startupOutputWindow.height),
            WINDOW_FORMAT_RGBA_8888);
        ANativeWindow_Buffer clearBuf{};
        if (ANativeWindow_lock(startupOutputWindow.window, &clearBuf, nullptr) == 0) {
            memset(clearBuf.bits, 0,
                   static_cast<size_t>(clearBuf.stride) *
                   static_cast<size_t>(clearBuf.height) * 4);
            ANativeWindow_unlockAndPost(startupOutputWindow.window);
            // The BufferQueue is now bound to a CPU producer for this window.
            // Any later createSwapchain attempt would fail with
            // VK_ERROR_NATIVE_WINDOW_IN_USE_KHR — pre-pin the taint so we
            // don't even try (see createSwapchain for rationale).
            g.windowCpuProducerLocked = true;
            LOGI("workerThread: cleared overlay to transparent");
        }
    } else if (startupOutputWindow) {
        LOGI("workerThread: skip startup CPU clear to preserve WSI output path");
    }

    // Drain any frames that were buffered during shader compilation.  Those
    // frames were captured while the overlay may have been dark (stale content
    // from a prior session), so feeding them into framegen would re-seed the
    // feedback loop.  Drop them now that we have posted a transparent clear.
    {
        std::deque<State::PendingFrame> stale;
        std::unique_lock<std::mutex> lock(g.mu);
        if (!g.pending.empty()) {
            LOGI("workerThread: draining %zu stale init frames", g.pending.size());
            stale.swap(g.pending);
        }
    }

    while (true) {
        State::PendingFrame pendingFrame{};
        {
            std::unique_lock<std::mutex> lock(g.mu);
            g.pendingCv.wait(lock, []{ return g.stopRequested.load(std::memory_order_acquire) || !g.pending.empty(); });
            if (g.stopRequested.load(std::memory_order_acquire)) return;
            pendingFrame = std::move(g.pending.front());
            g.pending.pop_front();
        }
        const auto frameWorkStartedAt = State::Clock::now();
        AHardwareBuffer *ahb = pendingFrame.ahb.get();
        if (ahb == nullptr) continue;

        const int newSlot = (g.presentsDone % 2 == 0) ? 0 : 1;
        const bool prepared = input.command && input.slot == newSlot && !needHistory &&
                              input.lease.get() == ahb;
        // FIFO eviction, bypass and failed generation must not reuse a
        // transfer for a different frame or overwrite an in-flight copy.
        if (input.command && !prepared) input.retire();
        auto &src = input.image;
        const int rc = prepared ? kOk : importAhbImage(g.vk, ahb, src);
        if (rc != kOk) {
            LOGW("importAhbImage failed rc=%d", rc);
            continue;
        }

        // Wait until blitThread is no longer reading the destination inSlot(s)
        // from two frames ago before overwriting them via Vulkan transfer.
        {
            std::unique_lock<std::mutex> blitLock(g.blitMu);
            if (needHistory) {
                g.blitDoneCv.wait(blitLock, [] { return !g.blitSlotBusy[0] && !g.blitSlotBusy[1]; });
            } else {
                g.blitDoneCv.wait(blitLock, [newSlot] { return !g.blitSlotBusy[newSlot]; });
            }
        }

        // Bootstrap: the very first capture has no predecessor, so seed BOTH
        // slots with the same pixels. That makes the optical flow for the first
        // present start from identical inputs. Only the real image is shown
        // until the feature history is ready.
        // During bypass LSFG's slot index stays fixed. Seed both slots
        // again when returning from a 60 FPS menu to a 30 FPS game.
        // Snapshot once: submission, pacing and counters must agree for this pair.
        const int factor = g.outputMultiplier.load(std::memory_order_relaxed);
        const auto vsync = g.vsyncPeriodNs.load(std::memory_order_relaxed);
        const bool runFramegen = g.adapter != nullptr && factor != 1
                                 && !DisplayCadence::originalsOnly(pendingFrame.timing.intervalNs, vsync)
                                 && !g.bypass.load(std::memory_order_relaxed)
                                 && !g.framegenAutoDisabled.load(std::memory_order_relaxed);
        // A missed game tick can double apparent motion. Advance LSFG's
        // feature history as usual, but never display a prediction across
        // this gap. Skipping dispatch leaves stale features in the next pair.
        const auto &timing = pendingFrame.timing;
        const auto interval = timing.intervalNs;
        if (profileFactor != factor || profileInterval != interval || !runFramegen) {
            prof = ProfileAccum{};
            cost = PairCost{};
            cadence = {};
            budget = PresentationBudget{g.expiredFrames.load(std::memory_order_relaxed)};
            g.profileSnapshotSamples.store(0, std::memory_order_relaxed);
            profileFactor = factor;
            profileInterval = interval;
        }
        const bool gap = runFramegen && !needHistory && !timing.follows(previous);
        // The first dispatch also seeds internal feature maps. Its synthetic
        // outputs are undefined even when both input images are identical.
        const bool realOnly = needHistory || gap;
        if (gap && (++gapCount <= 5 || gapCount % 60 == 0)) {
            LOGI("LSFG input gap %.1f ms, sequence %lld -> %lld, resuming from real frame (gaps=%llu)",
                 (timing.timestampNs - previous.timestampNs) / 1e6,
                 static_cast<long long>(previous.sequence), static_cast<long long>(timing.sequence),
                 static_cast<unsigned long long>(gapCount));
        }
        // Model 4 submits to the same queue. Record and submit inference
        // immediately, then retire the transfer fence before returning the
        // decoder buffer. Preserve the synchronous path for all other modes.
        auto retireInput = [&] {
            input.retire();
            pendingFrame.ahb.reset();
        };
        const bool defer = runFramegen && g.bankedOutputs && !needHistory && !gpuWantsPreLsfg();
        if (prepared) ++prof.earlyCopies;
        const bool copied = prepared ? true
            : defer ? copyAhbImage(src, g.inSlot[newSlot], &input.command)
            : runFramegen && needHistory
                ? processRealFrameIntoSlot(src, g.inSlot[0]) && processRealFrameIntoSlot(src, g.inSlot[1])
                : processRealFrameIntoSlot(src, g.inSlot[newSlot]);
        if (!copied || !defer) retireInput();
        if (!copied) {
            LOGW("frame input processing failed");
            continue;
        }

        g.framesCopied++;

        // PROFILE: input copy phase done.
        const auto tCopyDone = State::Clock::now();

        needHistory = !runFramegen;
        if (runFramegen) {
            const size_t first = g.adapter->nextOutput();
            // Ensure blitThread has finished reading g.outputs before presentContext
            // overwrites them. Because copy ran concurrently, blitOutputsBusy is
            // normally already false here.
            {
                std::unique_lock<std::mutex> blitLock(g.blitMu);
                g.blitDoneCv.wait(blitLock, [first] {
                    return !g.blitOutputsBusy || g.blitFirstOutput != first;
                });
            }
            // Account for waits on the previous output as well as queueing
            // and import. Never revive a pair rejected by continuity checks.
            const int previousTarget = cadence.target;
            if (realOnly) cadence = {};
            const int planned = realOnly ? 1 : cadence.select(factor, interval, vsync);
            if (cadence.target != previousTarget)
                budget = PresentationBudget{g.expiredFrames.load(std::memory_order_relaxed)};
            int renderFactor = planned;
            if (!realOnly) {
                if (factor > planned) prof.paced += factor - planned;
                const auto age = std::chrono::duration_cast<std::chrono::nanoseconds>(
                        State::Clock::now() - pendingFrame.queuedAt).count();
                renderFactor = budget.select(planned, interval, age,
                        g.expiredFrames.load(std::memory_order_relaxed), cadence.target > cadence.input * 2);
                if (g.bankedOutputs && renderFactor > 2 && cost.preferMidpoint(age, interval))
                    renderFactor = 2;
                if (g.bankedOutputs && renderFactor == 2 && factor == 2 &&
                    cost.tooLate(std::chrono::duration_cast<std::chrono::nanoseconds>(
                        frameWorkStartedAt - pendingFrame.queuedAt).count(), interval))
                    renderFactor = 1;
                if (planned > 1 && renderFactor == 1) ++prof.lateHistory;
                else if (renderFactor < planned) ++prof.lateMidpoints;
            }
            // A history-only submit still has one completion fence.
            const bool historyOnly = renderFactor == 1;
            const size_t count = historyOnly ? 1 : size_t(renderFactor - 1);
            const bool submitted = g.adapter->submit(g.inSlot[newSlot].image, renderFactor);
            if (defer) retireInput();
            if (!submitted) {
                g.framegenAutoDisabled.store(true, std::memory_order_relaxed);
                continue;
            }
            const auto tPresentDone = State::Clock::now();
            // Each adapter may publish its first image before the rest of a bank.
            auto waitOutput = [](size_t index) {
                if (g.adapter->wait(index)) return true;
                g.framegenAutoDisabled.store(true, std::memory_order_relaxed);
                return false;
            };
            const bool publishPasses = !realOnly && !historyOnly;
            const bool overlap = g.overlapInputs && factor >= 2 &&
                                 interval >= 16'000'000 && interval <= 17'000'000;
            if (overlap) {
                std::lock_guard<std::mutex> lock(g.mu);
                input.slot = 1 - newSlot;
                g.copyAhead = &input;
                input.prepareFront();
            }
            const bool completed = waitOutput(publishPasses ? 0 : count - 1);
            const auto firstReady = State::Clock::now();
            if (overlap) {
                std::lock_guard<std::mutex> lock(g.mu);
                g.copyAhead = nullptr;
            }
            if (!completed) continue;
            auto fenceTime = firstReady - tPresentDone;
            if (g.bankedOutputs && factor == 2 && renderFactor == 2)
                cost.observe(std::chrono::duration_cast<std::chrono::nanoseconds>(
                    firstReady - frameWorkStartedAt).count(), interval);

            // Accumulator for the actual time spent inside blitOutputToWindow
            // calls — excludes pacing sleep_until() time, which is idle, not
            // work. Reset each iteration; consumed by the profile logger below.
            int64_t blitWorkNsThisFrame = g.lastBlitWorkNs.load(std::memory_order_relaxed);

            State::Clock::duration captureInterval = State::Clock::duration::zero();
            const ShizukuTimingSample shizuku = loadShizukuTimingSample();
            const bool haveShizukuCadence =
                shizuku.enabled &&
                shizuku.frameTimeNs > 0 &&
                shizuku.timestampNs >= timing.timestampNs;
            const bool haveCaptureDelta =
                previous.timestampNs > 0 && timing.timestampNs > previous.timestampNs;
            if (realOnly) {
                emaInit = false;
                consecutiveOutliers = 0;
            } else if (haveShizukuCadence || haveCaptureDelta) {
                // Hard floor (125 Hz) and absolute ceiling (1 Hz). The ceiling
                // prevents the worker from sleeping for many seconds if the
                // source genuinely runs slower than 1 fps — at that point pacing
                // stops being useful and reactivity matters more.
                constexpr double minNs = 8.0  * 1'000'000.0;  // 125 Hz
                constexpr double absMaxNs = 1000.0 * 1'000'000.0; // 1 Hz

                double rawNs = haveCaptureDelta
                        ? static_cast<double>(pacedInterval(timing.timestampNs - previous.timestampNs, interval))
                        : static_cast<double>(shizuku.frameTimeNs);
                if (rawNs < minNs) rawNs = minNs;

                if (!emaInit) {
                    emaNs = rawNs;
                    emaInit = true;
                    consecutiveOutliers = 0;
                } else {
                    // Outlier detection via ratio: a frame > N× the running
                    // average (or < 1/N) is treated as a one-off glitch and
                    // does NOT update the EMA — otherwise a single spike of
                    // 500 ms on a 16 ms stream would poison the next dozen
                    // frames. Persistent outliers (≥3 in a row) mean the
                    // source regime has actually changed, so we reset and
                    // re-converge on the new rate. User-tunable (2.0..8.0).
                    const double kOutlier = static_cast<double>(
                        g.outlierRatioMicro.load(std::memory_order_relaxed)) / 1'000'000.0;
                    const bool outlier = rawNs > kOutlier * emaNs ||
                                         rawNs * kOutlier < emaNs;
                    if (outlier) {
                        consecutiveOutliers++;
                        if (consecutiveOutliers >= 3) {
                            emaNs = rawNs;           // reset: new regime
                            consecutiveOutliers = 0;
                        }
                    } else {
                        // TCP-RTT-style EMA. α=1/8 (default) reacts in ~8 frames
                        // and smooths ordinary jitter; user-tunable 0.05..0.5.
                        const double alpha = static_cast<double>(
                            g.emaAlphaMicro.load(std::memory_order_relaxed)) / 1'000'000.0;
                        emaNs = alpha * rawNs + (1.0 - alpha) * emaNs;
                        consecutiveOutliers = 0;
                    }
                }

                // Dynamic ceiling: 2× EMA gives enough headroom that a genuine
                // ±50% capture-rate variation is paced correctly, while a rare
                // outlier is clipped before it becomes a long sleep_until.
                double dynMaxNs = 2.0 * emaNs;
                if (dynMaxNs > absMaxNs) dynMaxNs = absMaxNs;
                if (rawNs > dynMaxNs) rawNs = dynMaxNs;

                // User-set output FPS cap. The cap applies to the *total* output
                // stream, and each capture produces (multiplier+1) frames, so
                // the floor on captureInterval is (multiplier+1) * 1e9 / cap.
                const int capHz = g.targetFpsCapHz.load(std::memory_order_relaxed);
                if (capHz > 0) {
                    const int framesPerPair = static_cast<int>(count) + 1;
                    const double capFloorNs =
                        static_cast<double>(framesPerPair) * 1'000'000'000.0
                        / static_cast<double>(capHz);
                    if (rawNs < capFloorNs) rawNs = capFloorNs;
                }

                (void)haveShizukuCadence;

                captureInterval = std::chrono::nanoseconds(
                    static_cast<int64_t>(rawNs));
            } else if (timing.timestampNs <= 0) {
                // Fallback for sources that don't provide a valid presentation timestamp.
                captureInterval = std::chrono::milliseconds(16);
            }
            previous = timing;

            // Only publish outputs actually rendered for this pair. The caller
            // can change the multiplier while the blit thread is still pacing it.
            const size_t outputCount = realOnly || historyOnly ? 0 : count;
            const bool sharedClock = cadence.useSharedClock(g.lsfg4, planned, renderFactor);
            if (sharedClock) {
                ++prof.clockPairs;
                // History-only pairs must use the same nominal period too.
                captureInterval = std::chrono::nanoseconds(interval);
            }
            g.presentsDone++;  // keep our slot indexing in sync with framegen's frameIdx
            auto scheduleOrigin = pendingFrame.queuedAt;
            if (publishPasses && interval > 0) {
                using Nanoseconds = std::chrono::nanoseconds;
                const auto work = std::chrono::duration_cast<Nanoseconds>(firstReady - frameWorkStartedAt).count();
                scheduleOrigin += Nanoseconds(presentationOffset(work, interval, renderFactor));
                // Don't amplify WebRTC arrival jitter into 3x/4x slot lengths.
                captureInterval = Nanoseconds(interval);
            }

            {
                std::unique_lock<std::mutex> blitLock(g.blitMu);
                g.blitDoneCv.wait(blitLock, [] { return !g.blitBusy; });
                g.pendingBlit = State::BlitJob{
                    .valid = true,
                    .firstOutput = first,
                    .outputCount = outputCount,
                    .newSlot = newSlot,
                    .sharedClock = sharedClock,
                    .fractionalStepNs = cadence.fractional() && renderFactor == planned ? vsync : 0,
                    .captureInterval = captureInterval,
                    .queuedAt = scheduleOrigin,
                };
                g.blitFirstOutput = first;
                g.readyOutputs = 1;
                g.outputFailed = false;
                g.blitOutputsBusy = publishPasses;
                g.blitSlotBusy[newSlot] = true;
                g.blitBusy = true;
            }
            g.blitCv.notify_one();

            // Blit the first output concurrently with the remaining dispatches.
            // The worker remains the only thread accessing the LSFG context.
            for (size_t i = 1; publishPasses && i < count; ++i) {
                const auto start = State::Clock::now();
                const bool ok = waitOutput(i);
                fenceTime += State::Clock::now() - start;
                {
                    std::lock_guard<std::mutex> lock(g.blitMu);
                    if (ok) g.readyOutputs = i + 1;
                    else g.outputFailed = true;
                }
                g.blitCv.notify_one();
                if (!ok) break;
            }

            // PROFILE: accumulate this frame's segments and emit a summary
            // every kProfileWindow frames.
            const auto tFrameEnd = State::Clock::now();
            using ns = std::chrono::nanoseconds;
            prof.copyNs     += std::chrono::duration_cast<ns>(tCopyDone     - frameWorkStartedAt).count();
            prof.presentNs  += std::chrono::duration_cast<ns>(tPresentDone  - tCopyDone).count();
            prof.waitIdleNs += std::chrono::duration_cast<ns>(fenceTime).count();
            prof.firstReadyNs += std::chrono::duration_cast<ns>(firstReady - frameWorkStartedAt).count();
            prof.blitNs     += blitWorkNsThisFrame;
            prof.totalNs    += std::chrono::duration_cast<ns>(tFrameEnd - frameWorkStartedAt).count();
            const int64_t actualWorkNs =
                std::chrono::duration_cast<ns>(tPresentDone - frameWorkStartedAt + fenceTime).count();
            if (g.bankedOutputs && renderFactor > 2)
                cost.observe(actualWorkNs, interval);
            adpf.report(actualWorkNs);
            prof.queueNs += std::chrono::duration_cast<ns>(
                frameWorkStartedAt - pendingFrame.queuedAt).count();
            prof.samples++;
            if (prof.samples >= kProfileWindow) {
                const double n = static_cast<double>(prof.samples);
                const double avgWaitIdleMs = (prof.waitIdleNs / n) / 1'000'000.0;
                const double avgWallEndMs  = (prof.totalNs    / n) / 1'000'000.0;
                const double avgQueueMs    = (prof.queueNs    / n) / 1'000'000.0;
                const double avgLatencyMs  = prof.blitCount > 0
                    ? (prof.captureToDisplayNs / static_cast<double>(prof.blitCount)) / 1'000'000.0
                    : 0.0;
                LOGW("frame profile (avg over %u): copy=%.2fms present=%.2fms waitIdle=%.2fms firstReady=%.2fms blitWork=%.2fms wallEnd=%.2fms queue=%.2fms latency=%.2fms (factor=%d outputs=%zu expired=%llu gaps=%llu posted=%llu vsyncNs=%lld lateMid=%u lateHistory=%u earlyCopies=%u paced=%u clockPairs=%u)",
                     prof.samples,
                     (prof.copyNs / n)     / 1'000'000.0,
                     (prof.presentNs / n)  / 1'000'000.0,
                     avgWaitIdleMs,
                     (prof.firstReadyNs / n) / 1'000'000.0,
                     (prof.blitNs / n)     / 1'000'000.0,
                     avgWallEndMs,
                     avgQueueMs,
                     avgLatencyMs,
                     factor, outputCount,
                     static_cast<unsigned long long>(g.expiredFrames.load(std::memory_order_relaxed)),
                     static_cast<unsigned long long>(gapCount),
                     static_cast<unsigned long long>(g.postedFrames.load(std::memory_order_relaxed)),
                     static_cast<long long>(g.vsyncPeriodNs.load(std::memory_order_relaxed)),
                     prof.lateMidpoints, prof.lateHistory, prof.earlyCopies, prof.paced, prof.clockPairs);
                // Publish the closed window so the benchmark JNI getter can
                // surface segment averages without scraping logcat.
                std::lock_guard<std::mutex> profileLock(g.profileMu);
                ++g.profileSerial;
                g.profileLateHistory = prof.lateHistory;
                g.profileFactor = factor;
                g.profileInterval = interval;
                g.profileSnapshotCopyNs.store(prof.copyNs, std::memory_order_relaxed);
                g.profileSnapshotPresentNs.store(prof.presentNs, std::memory_order_relaxed);
                g.profileSnapshotWaitIdleNs.store(prof.waitIdleNs, std::memory_order_relaxed);
                g.profileSnapshotBlitNs.store(prof.blitNs, std::memory_order_relaxed);
                g.profileSnapshotTotalNs.store(prof.totalNs, std::memory_order_relaxed);
                g.profileSnapshotQueueNs.store(prof.queueNs, std::memory_order_relaxed);
                g.profileSnapshotLatencyNs.store(prof.captureToDisplayNs, std::memory_order_relaxed);
                g.profileSnapshotBlitCount.store(prof.blitCount, std::memory_order_relaxed);
                g.profileSnapshotSamples.store(prof.samples, std::memory_order_relaxed);
                prof = ProfileAccum{};
            }
        } else {
            // Bypass mode (user toggled the switch) OR framegen unavailable
            // (createContext failed): blit the raw capture straight through.
            previous = {};
            emaInit = false;
            emaNs = 0.0;
            {
                std::unique_lock<std::mutex> blitLock(g.blitMu);
                g.blitDoneCv.wait(blitLock, [] { return !g.blitBusy; });
                g.pendingBlit = State::BlitJob{
                    .valid = true,
                    .newSlot = newSlot,
                    .captureInterval = State::Clock::duration::zero(),
                    .queuedAt = pendingFrame.queuedAt,
                };
                g.blitOutputsBusy = false;
                g.blitSlotBusy[newSlot] = true;
                g.blitBusy = true;
            }
            g.blitCv.notify_one();
        }
    }
    adpf.close();
}

} // namespace

int initRenderLoop(const RenderLoopConfig &cfg) {
    std::unique_lock<std::mutex> lock(g.mu);
    if (g.initialized) return kRenderLoopAlreadyInit;

    // multiplier in the prefs is the *total* output rate factor (2x = 60fps from 30fps);
    // framegen's generationCount is how many *extra* frames to interpolate per input
    // pair. So generationCount = multiplier - 1, and we allocate that many output AHBs.
    // (Mirrors lsfg-vk-android/src/context.cpp:80-81,101.)
    const int totalMult = cfg.multiplier > 1 ? cfg.multiplier : 2;
    g.multiplier = totalMult - 1;  // generationCount = N extra frames per pair
    g.hdr = cfg.hdr;
    const bool requestedNpu = cfg.npuPostProcessing;
    g.npuPreset = cfg.npuPreset < 0 ? 0 : (cfg.npuPreset > 4 ? 0 : cfg.npuPreset);
    g.npuUpscaleFactor = cfg.npuUpscaleFactor == 2 ? 2 : 1;
    g.npuAmount = clamp01(cfg.npuAmount);
    g.npuRadius = cfg.npuRadius < 0.5f ? 0.5f : (cfg.npuRadius > 2.0f ? 2.0f : cfg.npuRadius);
    g.npuThreshold = clamp01(cfg.npuThreshold);
    g.npuFp16 = cfg.npuFp16;
    // Default: if the user toggled the NPU category on but left the preset at
    // "Off", fall back to SHARPEN so something visible happens. Without this
    // the UI silently had no effect until the user scrolled down and picked a
    // preset, which read as "toggle does nothing".
    if (requestedNpu && g.npuPreset == 0 && g.npuUpscaleFactor != 2) {
        g.npuPreset = 1; // SHARPEN
    }
    const bool npuWantsWork = g.npuPreset != 0 || g.npuUpscaleFactor == 2;
    const bool npuAvailable = requestedNpu && npuWantsWork &&
        !nnapi_npu_accelerator_devices().empty();
    g.npuPostProcessing = npuAvailable;
    g.cpuPostProcessing = cfg.cpuPostProcessing;
    g.cpuPreset = cfg.cpuPreset < 0 ? 0 : (cfg.cpuPreset > 6 ? 0 : cfg.cpuPreset);
    g.cpuStrength = clamp01(cfg.cpuStrength);
    g.cpuSaturation = clamp01(cfg.cpuSaturation);
    g.cpuVibrance = clamp01(cfg.cpuVibrance);
    g.cpuVignette = clamp01(cfg.cpuVignette);
    g.gpuPostProcessing = cfg.gpuPostProcessing;
    g.gpuStage = cfg.gpuStage == 0 ? 0 : 1;
    g.gpuMethod = cfg.gpuMethod < 0 ? 0 : (cfg.gpuMethod > 15 ? 0 : cfg.gpuMethod);
    g.gpuUpscaleFactor = clampScale(cfg.gpuUpscaleFactor);
    g.gpuSharpness = clamp01(cfg.gpuSharpness);
    g.gpuStrength = clamp01(cfg.gpuStrength);
    g.gpuNoopLogged = false;
    if (g.gpuPostProcessing) {
        LOGI("GPU post-processing configured: method=%s stage=%s scale=%.2f sharp=%.2f strength=%.2f",
             gpuMethodName(g.gpuMethod), gpuStageName(g.gpuStage),
             g.gpuUpscaleFactor, g.gpuSharpness, g.gpuStrength);
    }
    if (requestedNpu && !npuAvailable) {
        LOGW("NPU post-processing requested but no dedicated NNAPI accelerator is available. NPU category disabled.");
    } else if (npuAvailable) {
        LOGI("NPU post-processing enabled: preset=%d upscale=%dx amount=%.2f radius=%.2f fp16=%d devices=%s",
             g.npuPreset, g.npuUpscaleFactor, g.npuAmount, g.npuRadius, (int)g.npuFp16,
             nnapi_npu_summary().c_str());
    }
    if (g.cpuPostProcessing) {
        LOGI("CPU post-processing enabled: preset=%d strength=%.2f sat=%.2f vibrance=%.2f vignette=%.2f",
             g.cpuPreset, g.cpuStrength, g.cpuSaturation, g.cpuVibrance, g.cpuVignette);
    }
    // The Android presets preserve at least 75% of each flow dimension.
    const float userFlow = (cfg.flowScale >= 0.75f && cfg.flowScale <= 1.0f) ? cfg.flowScale : 1.0f;
    g.flowScale = 1.0f / userFlow;
    applyPacingParamsImpl(cfg.targetFpsCap, cfg.emaAlpha, cfg.outlierRatio,
                          cfg.vsyncSlackMs, cfg.queueDepth);
    LOGI("Pacing: cap=%dHz alpha=%.3f outlier=%.2f slack=%.1fms queue=%d",
         g.targetFpsCapHz.load(std::memory_order_relaxed),
         static_cast<double>(g.emaAlphaMicro.load(std::memory_order_relaxed)) / 1'000'000.0,
         static_cast<double>(g.outlierRatioMicro.load(std::memory_order_relaxed)) / 1'000'000.0,
         static_cast<double>(g.vsyncSlackNs.load(std::memory_order_relaxed)) / 1'000'000.0,
         g.queueDepth.load(std::memory_order_relaxed));
    g.generatedFrames.store(0, std::memory_order_relaxed);
    g.expiredFrames.store(0, std::memory_order_relaxed);
    g.postedFrames.store(0, std::memory_order_relaxed);
    g.uniqueCaptures.store(0, std::memory_order_relaxed);
    g.postRingHead.store(0, std::memory_order_relaxed);
    for (auto &slot : g.postRingTimestamps) {
        slot.store(0, std::memory_order_relaxed);
    }
    g.pushLogCount.store(0, std::memory_order_relaxed);
    g.blitLogCount.store(0, std::memory_order_relaxed);
    g.lumaGateOpen      = false;
    g.lumaGateDarkCount = 0;
    g.lumaGateStartNs   = 0;
    g.shizukuSampleTimestampNs.store(0, std::memory_order_relaxed);
    g.shizukuFrameTimeNs.store(0, std::memory_order_relaxed);
    g.shizukuPacingJitterNs.store(0, std::memory_order_relaxed);
    g.framesCopied = 0;
    g.presentsDone = 0;
    g.profileSnapshotSamples.store(0, std::memory_order_relaxed);
    g.outputMultiplier.store(totalMult, std::memory_order_relaxed);
    // DO reset the framegen auto-disable latch — that flag tracks a driver
    // error tied to the previous device handle, which is being recreated here.
    // Carrying it forward would silently keep framegen off forever after one
    // bad submit, even on a healthy new device.
    g.framegenAutoDisabled.store(false, std::memory_order_relaxed);

    g.bankedOutputs = !cfg.legacy || cfg.classic;
    g.lsfg4 = !cfg.legacy && !cfg.classic;
    selectedMixed = cfg.mixed && !cfg.classic;
    int rc = create_session(g.vk, selectedMixed, !g.bankedOutputs);
    if (rc != kOk) {
        LOGE("create_session failed rc=%d", rc);
        if (g.copyFence != VK_NULL_HANDLE && g.vk.device != VK_NULL_HANDLE) {
            g.vk.fn.vkDestroyFence(g.vk.device, g.copyFence, nullptr);
            g.copyFence = VK_NULL_HANDLE;
        }
        destroy_session(g.vk);
        return kRenderLoopSessionFailed;
    }

    // A prefetch may only borrow the Vulkan queue during a worker fence
    // wait if the presenter cannot issue its own Vulkan work.
    char overlap[PROP_VALUE_MAX]{};
    __system_property_get("debug.xs214.overlap", overlap);
    g.overlapInputs = !cfg.legacy && !cfg.classic && !kEnableWsiSwapchain &&
        !g.gpuPostProcessing && (overlap[0] ? std::strcmp(overlap, "1") == 0 : selectedMixed);

    const uint32_t renderW = gpuWantsPreLsfg()
        ? std::max<uint32_t>(1, static_cast<uint32_t>(std::lround(cfg.width * g.gpuUpscaleFactor)))
        : cfg.width;
    const uint32_t renderH = gpuWantsPreLsfg()
        ? std::max<uint32_t>(1, static_cast<uint32_t>(std::lround(cfg.height * g.gpuUpscaleFactor)))
        : cfg.height;
    if (gpuWantsPreLsfg()) {
        LOGI("GPU pre-LSFG active: capture=%ux%u render=%ux%u method=%s",
             cfg.width, cfg.height, renderW, renderH, gpuMethodName(g.gpuMethod));
    }

    const VkFormat fmt = VK_FORMAT_R8G8B8A8_UNORM;
    for (int i = 0; i < 2; ++i) {
        rc = createAhbImage(g.vk, renderW, renderH, fmt, g.inSlot[i]);
        if (rc != kOk) {
            LOGE("createAhbImage(input %d) failed rc=%d", i, rc);
            lock.unlock(); // shutdownRenderLoop acquires g.mu again
            shutdownRenderLoop();
            return kRenderLoopBufferAlloc;
        }
        initInSlotImageLayout(g.inSlot[i].image);
    }
    // LSFG 4 shares features across outputs and completes the entire pair
    // together. Keep a second AHB bank so CPU presentation can overlap the
    // next inference without overwriting the previous pair.
    const int outputBuffers = g.multiplier * (g.bankedOutputs ? 2 : 1);
    g.outputs.resize(outputBuffers);
    for (int i = 0; i < outputBuffers; ++i) {
        rc = createAhbImage(g.vk, renderW, renderH, fmt, g.outputs[i]);
        if (rc != kOk) {
            LOGE("createAhbImage(output %d) failed rc=%d", i, rc);
            lock.unlock(); // shutdownRenderLoop acquires g.mu again
            shutdownRenderLoop();
            return kRenderLoopBufferAlloc;
        }
        initInSlotImageLayout(g.outputs[i].image);
    }

    if (!createFramegenContext(cfg)) {
        lock.unlock();
        shutdownRenderLoop();
        return kRenderLoopFramegenDisabled;
    }

    g.initialized = true;
    g.stopRequested.store(false, std::memory_order_release);
    g.pendingBlit = {};
    g.blitBusy = false;
    g.blitOutputsBusy = false;
    g.blitSlotBusy[0] = false;
    g.blitSlotBusy[1] = false;
    g.lastBlitWorkNs.store(0, std::memory_order_relaxed);
    g.blitWorker = std::thread(blitThreadFunc);
    g.worker = std::thread(workerThread);
    // Do NOT build the swapchain here. At initContext time the overlay's
    // Surface is still owned by the mirror VirtualDisplay producer — it's
    // only detached when setLsfgMode() runs (which retargets the VD to the
    // ImageReader). Creating the swapchain before that point races against
    // ANativeWindow's single-producer rule. The first blitOutputToWindow
    // call after LSFG mode is live builds it lazily.
    LOGI("Render loop initialised: capture=%ux%u render=%ux%u totalMult=%dx (gen=%d extra) flowScale=%.2f(internal=%.2f) hdr=%d npu=%d cpu=%d gpu=%d",
         cfg.width, cfg.height, renderW, renderH, totalMult, g.multiplier,
         userFlow, g.flowScale,
         (int)g.hdr, (int)g.npuPostProcessing,
         (int)g.cpuPostProcessing, (int)g.gpuPostProcessing);
    return kOk;
}

void setOutputSurface(ANativeWindow *win, uint32_t w, uint32_t h) {
    std::lock_guard<std::mutex> lock(g.mu);
    // Always tear down any prior swapchain first — it holds a VkSurfaceKHR
    // which holds an ANativeWindow reference, and the spec requires the
    // surface outlive the swapchain but be destroyed before the window.
    destroySwapchain();
    if (g.outWindow != nullptr) {
        ANativeWindow_release(g.outWindow);
        g.outWindow = nullptr;
    }
    if (win != nullptr) {
        ANativeWindow_acquire(win);
        g.outWindow = win;
        g.outWidth = w;
        g.outHeight = h;
        g.winGeomW = 0;
        g.winGeomH = 0;
        g.winGeomFmt = 0;
        g.swapWinW = w;
        g.swapWinH = h;
        // Fresh ANativeWindow — its BufferQueue producer slot is empty until
        // the first ANativeWindow_lock or vkCreateAndroidSurfaceKHR succeeds.
        // Reset the taint so a new window can take the WSI fast path even if
        // a previous one was poisoned for CPU.
        g.windowCpuProducerLocked = false;
        // WSI swapchain is only useful when no CPU-side post-process is
        // running. If NPU or CPU filters are on, they need to read/write the
        // pixels on CPU and the CPU blit path handles that; switching to the
        // swapchain would break them because ANativeWindow_lock can't be
        // mixed with Vulkan-side presents on the same surface.
        //
        // Important for the in-app PeaSyo SurfaceView path: creating the
        // swapchain synchronously here is too early on some OEM stacks. Right
        // after surfaceCreated/surfaceChanged the BLAST-backed native window
        // exists, but a direct vkCreateAndroidSurfaceKHR can still SIGSEGV in
        // the vendor driver before the stream session has even started. The
        // render path already has a lazy WSI build in blitOutputToWindow();
        // keep setOutputSurface limited to attaching the window and let the
        // worker build the swapchain on first actual output frame instead.
        const bool cpuPostActive = g.npuPostProcessing || g.cpuPostProcessing;
        if (kEnableWsiSwapchain && !cpuPostActive && g.initialized) {
            LOGI("Output surface attached %ux%u native=%p path=WSI (lazy create on first blit)",
                 w, h, static_cast<void *>(win));
        } else {
            const char *why = !kEnableWsiSwapchain ? "WSI disabled"
                            : cpuPostActive         ? "post-process=on"
                            : !g.initialized        ? "pre-init"
                                                    : "unknown";
            LOGI("Output surface attached %ux%u native=%p path=CPU (%s)",
                 w, h, static_cast<void *>(win), why);
        }
    } else {
        g.outWidth = 0;
        g.outHeight = 0;
        g.winGeomW = 0;
        g.winGeomH = 0;
        g.winGeomFmt = 0;
        g.swapWinW = 0;
        g.swapWinH = 0;
        LOGI("Output surface detached");
    }
}

void pushFrame(std::shared_ptr<AHardwareBuffer> ahb, int64_t timestampNs, int64_t intervalNs, int64_t sequence) {
    if (ahb == nullptr) return;
    const uint32_t pushLogIndex = g.pushLogCount.load(std::memory_order_relaxed);
    if (pushLogIndex < 30) {
        AHardwareBuffer_Desc desc{};
        AHardwareBuffer_describe(ahb.get(), &desc);
        if (g.pushLogCount.fetch_add(1, std::memory_order_relaxed) < 30) {
            LOGI("pushFrame #%u ahb=%ux%u stride=%u fmt=%u usage=0x%llx ts=%lld",
                 pushLogIndex + 1, desc.width, desc.height, desc.stride, desc.format,
                 static_cast<unsigned long long>(desc.usage),
                 static_cast<long long>(timestampNs));
        }
    }

    g.uniqueCaptures.fetch_add(1, std::memory_order_relaxed);

    // Return an evicted Image outside the render-loop mutex.
    std::shared_ptr<AHardwareBuffer> evicted;
    {
        std::lock_guard<std::mutex> lock(g.mu);
        if (!g.initialized || g.stopRequested.load(std::memory_order_acquire)) return;
        // In framegen mode temporal continuity matters: throwing away older
        // captures widens the pair LSFG sees and causes optical-flow artifacts
        // on fast camera movement. So we keep a short FIFO.
        //
        // However, once the queue is saturated the worker is already too far
        // behind for continuity to hold — at that point dropping the NEW frame
        // pins the user on stale content (hundreds of ms old) and the overlay
        // feels stutter-y. Drop the OLDEST instead to prioritise freshness;
        // the continuity we lose is between two already-doomed frames.
        const size_t maxPending = static_cast<size_t>(
            g.queueDepth.load(std::memory_order_relaxed));
        if (g.pending.size() >= maxPending) {
            evicted = std::move(g.pending.front().ahb);
            g.pending.pop_front();
        }
        g.pending.push_back(State::PendingFrame{
            .ahb = std::move(ahb),
            .queuedAt = State::Clock::now(),
            .timing = {timestampNs, intervalNs, sequence},
        });
        if (g.copyAhead) g.copyAhead->prepareFront();
    }
    g.pendingCv.notify_one();
}

void shutdownRenderLoop() {
    {
        std::lock_guard<std::mutex> lock(g.mu);
        g.stopRequested.store(true, std::memory_order_release);
    }
    {
        std::lock_guard<std::mutex> blitLock(g.blitMu);
    }
    g.pendingCv.notify_all();
    g.blitCv.notify_all();
    g.blitDoneCv.notify_all();
    if (g.worker.joinable()) g.worker.join();
    if (g.blitWorker.joinable()) g.blitWorker.join();

    std::deque<State::PendingFrame> discarded;
    {
        std::lock_guard<std::mutex> lock(g.mu);
        discarded.swap(g.pending);

        g.adapter.reset();

        for (auto &o : g.outputs) destroyAhbImage(g.vk, o);
        g.outputs.clear();
        g.gpuPost.reset(g.vk);
        destroyAhbImage(g.vk, g.gpuPostImage);
        for (int i = 0; i < 2; ++i) destroyAhbImage(g.vk, g.inSlot[i]);
        g.npuPost.reset();
        g.cpuPost.reset();

        // Destroy swapchain (and its surface) before the underlying ANativeWindow
        // is touched — surface destruction drops its internal window ref.
        // g.outWindow is intentionally kept live so the worker thread can still
        // blit during the next session's shader-compilation window (before
        // setOutputSurface is called).  setOutputSurface always releases the
        // old reference before acquiring the new one, so there is no leak.
        destroySwapchain();
        g.swapWinW = 0;
        g.swapWinH = 0;

        if (g.copyFence != VK_NULL_HANDLE && g.vk.device != VK_NULL_HANDLE) {
            g.vk.fn.vkDestroyFence(g.vk.device, g.copyFence, nullptr);
            g.copyFence = VK_NULL_HANDLE;
        }
        destroy_session(g.vk);
        g.initialized = false;
        g.generatedFrames.store(0, std::memory_order_relaxed);
        g.postedFrames.store(0, std::memory_order_relaxed);
        g.uniqueCaptures.store(0, std::memory_order_relaxed);
        g.postRingHead.store(0, std::memory_order_relaxed);
        for (auto &slot : g.postRingTimestamps) {
            slot.store(0, std::memory_order_relaxed);
        }
        g.shizukuSampleTimestampNs.store(0, std::memory_order_relaxed);
        g.shizukuFrameTimeNs.store(0, std::memory_order_relaxed);
        g.shizukuPacingJitterNs.store(0, std::memory_order_relaxed);
    }
    LOGI("Render loop shut down");
}

uint64_t getGeneratedFrameCount() {
    return g.generatedFrames.load(std::memory_order_relaxed);
}

uint64_t getPostedFrameCount() {
    return g.postedFrames.load(std::memory_order_relaxed);
}

uint64_t getUniqueCaptureCount() {
    return g.uniqueCaptures.load(std::memory_order_relaxed);
}

double getAverageQueueMs() {
    const int64_t samples = g.profileSnapshotSamples.load(std::memory_order_relaxed);
    if (samples <= 0) return 0.0;
    const int64_t queueNs = g.profileSnapshotQueueNs.load(std::memory_order_relaxed);
    return (static_cast<double>(queueNs) / samples) / 1'000'000.0;
}

double getAverageLatencyMs() {
    const int64_t blitCount = g.profileSnapshotBlitCount.load(std::memory_order_relaxed);
    if (blitCount <= 0) return 0.0;
    const int64_t latencyNs = g.profileSnapshotLatencyNs.load(std::memory_order_relaxed);
    return (static_cast<double>(latencyNs) / blitCount) / 1'000'000.0;
}

uint32_t getProfileWindowNs(int64_t *out, uint32_t cap) {
    // out layout: [copyNs, presentNs, waitIdleNs, blitNs, totalNs, samples].
    // Each value is the SUM over the last completed kProfileWindow window;
    // divide by samples for per-frame averages. Returns 6 or 11 when populated, 0
    // when no window has closed yet (samples==0) or when out is too small.
    if (out == nullptr || cap < 6) return 0;
    std::lock_guard<std::mutex> profileLock(g.profileMu);
    const int64_t samples = g.profileSnapshotSamples.load(std::memory_order_relaxed);
    if (samples <= 0) return 0;
    out[0] = g.profileSnapshotCopyNs.load(std::memory_order_relaxed);
    out[1] = g.profileSnapshotPresentNs.load(std::memory_order_relaxed);
    out[2] = g.profileSnapshotWaitIdleNs.load(std::memory_order_relaxed);
    out[3] = g.profileSnapshotBlitNs.load(std::memory_order_relaxed);
    out[4] = g.profileSnapshotTotalNs.load(std::memory_order_relaxed);
    out[5] = samples;
    if (cap >= 11) {
        out[6] = g.profileSerial;
        out[7] = g.profileSnapshotQueueNs.load(std::memory_order_relaxed);
        out[8] = g.profileLateHistory;
        out[9] = g.profileFactor;
        out[10] = g.profileInterval;
        return 11;
    }
    return 6;
}

uint32_t getRecentPostIntervalsNs(int64_t *outIntervalsNs, uint32_t cap) {
    if (outIntervalsNs == nullptr || cap == 0) return 0;
    // Snapshot the ring head. Entries from (head - kPostRingSize) to (head-1)
    // are populated (older ones are overwritten by wrap-around). For intervals
    // we need consecutive pairs, so we can produce at most min(cap, N-1)
    // where N is how many valid entries are present.
    const uint64_t head = g.postRingHead.load(std::memory_order_acquire);
    if (head < 2) return 0;  // need at least 2 timestamps for one interval
    const uint64_t validEntries = std::min<uint64_t>(head, State::kPostRingSize);
    const uint64_t available = validEntries - 1;
    const uint32_t want = static_cast<uint32_t>(std::min<uint64_t>(cap, available));
    // Walk the ring newest-first: slot (head-1), (head-2), ... subtracting
    // successive pairs to produce intervals. Skip the pair if either half
    // is zero (race with concurrent write during startup).
    uint32_t written = 0;
    uint64_t prevTs = g.postRingTimestamps[(head - 1) % State::kPostRingSize]
                          .load(std::memory_order_relaxed);
    for (uint32_t i = 1; i <= want && written < cap; ++i) {
        const uint64_t slot = (head - 1 - i) % State::kPostRingSize;
        const uint64_t ts = g.postRingTimestamps[slot].load(std::memory_order_relaxed);
        if (ts == 0 || prevTs == 0 || prevTs < ts) {
            // Either a torn read (zero) or non-monotonic (wraparound race):
            // stop and return what we have.
            break;
        }
        outIntervalsNs[written++] = static_cast<int64_t>(prevTs - ts);
        prevTs = ts;
    }
    return written;
}

void setBypass(bool bypass) {
    g.bypass.store(bypass, std::memory_order_relaxed);
}

void setOutputMultiplier(int multiplier) {
    g.outputMultiplier.store(multiplier, std::memory_order_relaxed);
}

void setVsyncPeriodNs(int64_t periodNs) {
    if (periodNs < 0) periodNs = 0;
    g.vsyncPeriodNs.store(periodNs, std::memory_order_relaxed);
}

void setPacingParams(int targetFpsCap, float emaAlpha, float outlierRatio,
                     float vsyncSlackMs, int queueDepth) {
    applyPacingParamsImpl(targetFpsCap, emaAlpha, outlierRatio,
                          vsyncSlackMs, queueDepth);
}

void setShizukuTimingEnabled(bool enabled) {
    g.shizukuTimingEnabled.store(enabled, std::memory_order_relaxed);
    if (!enabled) {
        g.shizukuSampleTimestampNs.store(0, std::memory_order_relaxed);
        g.shizukuFrameTimeNs.store(0, std::memory_order_relaxed);
        g.shizukuPacingJitterNs.store(0, std::memory_order_relaxed);
    }
    LOGI("Shizuku timing %s", enabled ? "enabled" : "disabled");
}

void reportShizukuTiming(int64_t timestampNs,
                         int64_t frameTimeNs,
                         int64_t pacingJitterNs) {
    if (!g.shizukuTimingEnabled.load(std::memory_order_relaxed)) return;
    g.shizukuSampleTimestampNs.store(timestampNs, std::memory_order_relaxed);
    g.shizukuFrameTimeNs.store(frameTimeNs, std::memory_order_relaxed);
    g.shizukuPacingJitterNs.store(
        pacingJitterNs >= 0 ? pacingJitterNs : 0,
        std::memory_order_relaxed);
}

} // namespace lsfg_android
