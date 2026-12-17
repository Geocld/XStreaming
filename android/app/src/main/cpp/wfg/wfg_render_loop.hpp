#pragma once

#include <android/hardware_buffer.h>
#include <android/native_window.h>

#include <cstdint>
#include <string>

namespace xstreaming::wfg {

enum RenderLoopResult : int {
    kRenderLoopOk = 0,
    kRenderLoopInvalidArgument = 1,
    kRenderLoopVulkanUnavailable = 2,
    kRenderLoopUnsupported = 3,
    kRenderLoopInitializationFailed = 4,
};

int initRenderLoop(
    uint32_t width,
    uint32_t height,
    uint32_t flowShortSide,
    uint32_t targetFps,
    float refreshRate
);
void setRenderLoopOutputSurface(ANativeWindow* window, uint32_t width, uint32_t height);
bool pushRenderLoopFrame(AHardwareBuffer* buffer, int64_t timestampNs, int64_t intervalNs);
bool isRenderLoopFailed();
uint64_t getRenderLoopCapturedFrameCount();
uint64_t getRenderLoopGeneratedFrameCount();
uint64_t getRenderLoopPostedFrameCount();
std::string getRenderLoopFailureReason();
void shutdownRenderLoop();

}  // namespace xstreaming::wfg
