#include "wfg_render_loop.hpp"

#include <android/hardware_buffer_jni.h>
#include <android/native_window_jni.h>
#include <jni.h>

extern "C" JNIEXPORT jint JNICALL
Java_com_xstreaming_wfg_WfgNativeBridge_initContext(
    JNIEnv*,
    jclass,
    jint width,
    jint height,
    jint flowShortSide,
    jint targetFps,
    jfloat refreshRate
) {
    if (
        width <= 0 ||
        height <= 0 ||
        (flowShortSide != 180 && flowShortSide != 252) ||
        targetFps <= 0 ||
        refreshRate <= 0.0f
    ) {
        return xstreaming::wfg::kRenderLoopInvalidArgument;
    }
    return xstreaming::wfg::initRenderLoop(
        static_cast<uint32_t>(width),
        static_cast<uint32_t>(height),
        static_cast<uint32_t>(flowShortSide),
        static_cast<uint32_t>(targetFps),
        static_cast<float>(refreshRate)
    );
}

extern "C" JNIEXPORT void JNICALL
Java_com_xstreaming_wfg_WfgNativeBridge_setOutputSurface(
    JNIEnv* env,
    jclass,
    jobject surface,
    jint width,
    jint height
) {
    ANativeWindow* window = surface == nullptr
        ? nullptr
        : ANativeWindow_fromSurface(env, surface);
    xstreaming::wfg::setRenderLoopOutputSurface(
        window,
        width > 0 ? static_cast<uint32_t>(width) : 0,
        height > 0 ? static_cast<uint32_t>(height) : 0
    );
    if (window != nullptr) {
        ANativeWindow_release(window);
    }
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_xstreaming_wfg_WfgNativeBridge_pushFrame(
    JNIEnv* env,
    jclass,
    jobject hardwareBuffer,
    jlong timestampNs,
    jlong intervalNs
) {
    if (hardwareBuffer == nullptr) {
        return JNI_FALSE;
    }
    AHardwareBuffer* buffer = AHardwareBuffer_fromHardwareBuffer(env, hardwareBuffer);
    return xstreaming::wfg::pushRenderLoopFrame(buffer, timestampNs, intervalNs)
        ? JNI_TRUE
        : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_xstreaming_wfg_WfgNativeBridge_isFailed(JNIEnv*, jclass) {
    return xstreaming::wfg::isRenderLoopFailed() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jlong JNICALL
Java_com_xstreaming_wfg_WfgNativeBridge_getCapturedFrameCount(JNIEnv*, jclass) {
    return static_cast<jlong>(xstreaming::wfg::getRenderLoopCapturedFrameCount());
}

extern "C" JNIEXPORT jlong JNICALL
Java_com_xstreaming_wfg_WfgNativeBridge_getGeneratedFrameCount(JNIEnv*, jclass) {
    return static_cast<jlong>(xstreaming::wfg::getRenderLoopGeneratedFrameCount());
}

extern "C" JNIEXPORT jlong JNICALL
Java_com_xstreaming_wfg_WfgNativeBridge_getPostedFrameCount(JNIEnv*, jclass) {
    return static_cast<jlong>(xstreaming::wfg::getRenderLoopPostedFrameCount());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_xstreaming_wfg_WfgNativeBridge_getFailureReason(JNIEnv* env, jclass) {
    const std::string reason = xstreaming::wfg::getRenderLoopFailureReason();
    return env->NewStringUTF(reason.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_com_xstreaming_wfg_WfgNativeBridge_destroyContext(JNIEnv*, jclass) {
    xstreaming::wfg::shutdownRenderLoop();
}
