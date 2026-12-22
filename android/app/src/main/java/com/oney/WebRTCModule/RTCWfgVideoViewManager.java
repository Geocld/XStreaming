package com.oney.WebRTCModule;

import com.facebook.react.uimanager.SimpleViewManager;
import com.facebook.react.uimanager.ThemedReactContext;
import com.facebook.react.uimanager.annotations.ReactProp;

public final class RTCWfgVideoViewManager extends SimpleViewManager<RTCWfgVideoView> {
    private static final String REACT_CLASS = "RTCWfgVideoView";

    @Override
    public String getName() {
        return REACT_CLASS;
    }

    @Override
    public RTCWfgVideoView createViewInstance(ThemedReactContext context) {
        return new RTCWfgVideoView(context);
    }

    @ReactProp(name = "mirror")
    public void setMirror(RTCWfgVideoView view, boolean mirror) {
        view.setMirror(mirror);
    }

    @ReactProp(name = "objectFit")
    public void setObjectFit(RTCWfgVideoView view, String objectFit) {
        view.setObjectFit(objectFit);
    }

    @ReactProp(name = "streamURL")
    public void setStreamURL(RTCWfgVideoView view, String streamURL) {
        view.setStreamURL(streamURL);
    }

    @ReactProp(name = "zOrder")
    public void setZOrder(RTCWfgVideoView view, int zOrder) {
        view.setZOrder(zOrder);
    }

    @ReactProp(name = "videoFormat")
    public void setVideoFormat(RTCWfgVideoView view, String videoFormat) {
        view.setVideoFormat(videoFormat);
    }

    @ReactProp(name = "flow")
    public void setFlow(RTCWfgVideoView view, String flow) {
        view.setFlowProfile(flow);
    }

    @ReactProp(name = "bypass", defaultBoolean = false)
    public void setBypass(RTCWfgVideoView view, boolean bypass) {
        view.setBypass(bypass);
    }

    @ReactProp(name = "videoFps", defaultInt = 0)
    public void setVideoFps(RTCWfgVideoView view, int videoFps) {
        view.setVideoFps(videoFps);
    }

    @ReactProp(name = "fsrEnabled", defaultBoolean = false)
    public void setFsrEnabled(RTCWfgVideoView view, boolean enabled) {
        view.setFsrEnabled(enabled);
    }

    @ReactProp(name = "fsrSharpness", defaultFloat = 2f)
    public void setFsrSharpness(RTCWfgVideoView view, float sharpness) {
        view.setFsrSharpness(sharpness);
    }

    @ReactProp(name = "enhancementMode")
    public void setEnhancementMode(RTCWfgVideoView view, String mode) {
        view.setEnhancementMode(mode);
    }
}
