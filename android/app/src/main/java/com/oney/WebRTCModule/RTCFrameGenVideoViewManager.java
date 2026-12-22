package com.oney.WebRTCModule;

import com.facebook.react.uimanager.SimpleViewManager;
import com.facebook.react.uimanager.ThemedReactContext;
import com.facebook.react.uimanager.annotations.ReactProp;
import com.xstreaming.framegen.FrameMultiplier;

public class RTCFrameGenVideoViewManager extends SimpleViewManager<RTCFrameGenVideoView> {
    private static final String REACT_CLASS = "RTCFrameGenVideoView";

    @Override
    public String getName() {
        return REACT_CLASS;
    }

    @Override
    public RTCFrameGenVideoView createViewInstance(ThemedReactContext context) {
        return new RTCFrameGenVideoView(context);
    }

    @ReactProp(name = "mirror")
    public void setMirror(RTCFrameGenVideoView view, boolean mirror) {
        view.setMirror(mirror);
    }

    @ReactProp(name = "objectFit")
    public void setObjectFit(RTCFrameGenVideoView view, String objectFit) {
        view.setObjectFit(objectFit);
    }

    @ReactProp(name = "streamURL")
    public void setStreamURL(RTCFrameGenVideoView view, String streamURL) {
        view.setStreamURL(streamURL);
    }

    @ReactProp(name = "zOrder")
    public void setZOrder(RTCFrameGenVideoView view, int zOrder) {
        view.setZOrder(zOrder);
    }

    @ReactProp(name = "videoFormat")
    public void setVideoFormat(RTCFrameGenVideoView view, String videoFormat) {
        view.setVideoFormat(videoFormat);
    }

    @ReactProp(name = "fsrEnabled", defaultBoolean = false)
    public void setFsrEnabled(RTCFrameGenVideoView view, boolean enabled) {
        view.setFsrEnabled(enabled);
    }

    @ReactProp(name = "fsrSharpness", defaultFloat = 2f)
    public void setFsrSharpness(RTCFrameGenVideoView view, float sharpness) {
        view.setFsrSharpness(sharpness);
    }

    @ReactProp(name = "enhancementMode")
    public void setEnhancementMode(RTCFrameGenVideoView view, String mode) {
        view.setEnhancementMode(mode);
    }

    @ReactProp(name = "logVerbose", defaultBoolean = false)
    public void setLogVerbose(RTCFrameGenVideoView view, boolean enabled) {
        view.setLogVerbose(enabled);
    }

    @ReactProp(name = "framegenLegacy", defaultBoolean = false)
    public void setFramegenLegacy(RTCFrameGenVideoView view, boolean legacy) {
        view.setFramegenLegacy(legacy);
    }

    @ReactProp(name = "framegenGuard", defaultInt = 0)
    public void setFramegenGuard(RTCFrameGenVideoView view, int guard) {
        view.setFramegenGuard(guard);
    }

    @ReactProp(name = "framegenMixed", defaultBoolean = false)
    public void setFramegenMixed(RTCFrameGenVideoView view, boolean mixed) {
        view.setFramegenMixed(mixed);
    }

    @ReactProp(name = "framegenPyramid", defaultInt = 0)
    public void setFramegenPyramid(RTCFrameGenVideoView view, int mode) {
        view.setFramegenPyramid(mode);
    }

    @ReactProp(name = "framegenQuality", defaultInt = 1)
    public void setFramegenQuality(RTCFrameGenVideoView view, int quality) {
        view.setFramegenQuality(quality);
    }

    @ReactProp(name = "framegenMultiplier", defaultInt = FrameMultiplier.DEFAULT_MULTIPLIER)
    public void setFramegenMultiplier(RTCFrameGenVideoView view, int multiplier) {
        view.setFramegenMultiplier(multiplier);
    }

    @ReactProp(name = "videoFps", defaultInt = 60)
    public void setVideoFps(RTCFrameGenVideoView view, int fps) {
        view.setVideoFps(fps);
    }

    @ReactProp(name = "bypass", defaultBoolean = false)
    public void setBypass(RTCFrameGenVideoView view, boolean bypass) {
        view.setBypass(bypass);
    }
}
