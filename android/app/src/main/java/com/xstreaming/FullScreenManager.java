package com.xstreaming;

import android.app.Activity;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageInfo;
import android.content.res.Configuration;
import android.database.ContentObserver;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.hardware.Sensor;
import android.net.ConnectivityManager;
import android.net.NetworkInfo;
import android.os.Vibrator;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;
import android.os.Build;
import android.view.WindowManager;

import com.facebook.react.bridge.Arguments;
import com.facebook.react.bridge.LifecycleEventListener;
import com.facebook.react.bridge.Promise;
import com.facebook.react.bridge.ReactApplicationContext;
import com.facebook.react.bridge.ReactContextBaseJavaModule;
import com.facebook.react.bridge.ReactMethod;
import com.facebook.react.bridge.UiThreadUtil;
import com.facebook.react.bridge.WritableArray;
import com.facebook.react.bridge.WritableMap;
import com.facebook.react.bridge.WritableNativeMap;
import android.webkit.WebView;

import java.util.ArrayList;
import java.util.List;

public class FullScreenManager extends ReactContextBaseJavaModule {

    private final ReactApplicationContext reactContext;

    public FullScreenManager(ReactApplicationContext reactContext) {
        super(reactContext);
        this.reactContext = reactContext;
        sInstance = this;
    }

    @Override
    public void initialize() {}

    @Override
    public String getName() {
        return "FullScreenManager";
    }

    @ReactMethod
    private void immersiveModeOn() {
        final Activity reactActivity = getCurrentActivity();

        final int flags = View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY;

        if (reactActivity != null) {
            reactActivity.runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                        WindowManager.LayoutParams layoutParams = reactActivity.getWindow().getAttributes();
                        layoutParams.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
                        reactActivity.getWindow().setAttributes(layoutParams);
                    }
                    reactActivity.getWindow()
                            .getDecorView()
                            .setSystemUiVisibility(flags);
                }
            });
        }
    }
    @ReactMethod
    private void immersiveModeOff() {
        final Activity reactActivity = getCurrentActivity();
        final int flag = View.SYSTEM_UI_FLAG_VISIBLE;

        if (reactActivity != null) {
            reactActivity.runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    reactActivity.getWindow()
                            .getDecorView()
                            .setSystemUiVisibility(flag);
                }
            });
        }
    }

    /**
     * Forces one full window traversal (layout + draw).
     *
     * The stream window hosts native SurfaceView layers, and React views that
     * are attached while such a window is idle can end up laid out but never
     * painted - the portrait perf HUD showed up as an empty black band and only
     * appeared after the next dialog opened/closed. Asking the decor view for a
     * traversal makes the newly attached views paint immediately.
     */
    @ReactMethod
    public void refreshWindow() {
        final Activity activity = getCurrentActivity();
        if (activity == null) {
            return;
        }
        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                View decor = activity.getWindow().getDecorView();
                decor.requestLayout();
                decor.invalidate();
            }
        });
    }

    /**
     * Process-wide orientation state. This is deliberately static: it must
     * survive React Native page changes, JS reloads and activity restarts so
     * a direction the user locked (possibly a 180-degree reversed one) is not
     * thrown away when a stream ends, a dialog shows up, or a page regains
     * focus. Every orientation write now derives from this single state.
     *
     * sAxis  : "landscape" / "portrait" while a stream is active, null otherwise
     * sFrozen: system auto-rotate is OFF and the current rotation must be kept
     *          across the whole app, including reverse (180°) orientations.
     */
    private static String sAxis = null;
    private static boolean sFrozen = false;
    private static FullScreenManager sInstance = null;
    private static ContentObserver sAutoRotateObserver = null;

    /**
     * mode: "landscape" | "portrait"  -> entering / resuming a stream
     *       "release"   | "unlocked"  -> no stream active any more
     *       "sync"                    -> re-apply without changing the state
     *
     * All modes go through applyGlobalOrientation(), the single decision point:
     *   auto-rotate ON  -> USER (home) or SENSOR_<axis> (stream)
     *   auto-rotate OFF -> LOCKED, freezing whatever rotation the display has,
     *                     including a 180-degree reversed one.
     *
     * JS no longer resets direction on exit / focus / dialog confirm: those
     * paths only report "stream inactive", which must NOT clear sFrozen.
     */
    @ReactMethod
    public void setStreamOrientation(String mode) {
        if ("landscape".equals(mode) || "portrait".equals(mode)) {
            sAxis = mode;
            if (!isAutoRotateEnabled()) {
                // Switch OFF: keep an already frozen rotation only when it is
                // on the requested axis (leaving a stream and re-entering it).
                // A cold start may have been frozen in the home screen's
                // portrait shape, so the stream still has to force its axis.
                Activity activity = getCurrentActivity();
                if (!sFrozen || activity == null
                        || !currentOrientationMatchesAxis(activity, sAxis)) {
                    sFrozen = true;
                    registerAutoRotateObserver();
                    applyOrientation("portrait".equals(sAxis)
                            ? ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
                            : ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE);
                    return;
                }
            }
        } else if ("release".equals(mode) || "unlocked".equals(mode)) {
            // Leaving a stream used to unlock to USER, which snapped a
            // 180-degree-locked picture back upright; re-entering then locked
            // it upright again. Only the axis is cleared here.
            sAxis = null;
        }
        registerAutoRotateObserver();
        applyGlobalOrientation();
    }

    /** The one place that decides the requested orientation. */
    private void applyGlobalOrientation() {
        if (!isAutoRotateEnabled()) {
            // Switch OFF: keep the current rotation everywhere - home screen,
            // quick settings, dialogs, and across stream sessions. LOCKED
            // freezes the display as-is, so a reversed view stays reversed.
            sFrozen = true;
            applyOrientation(ActivityInfo.SCREEN_ORIENTATION_LOCKED);
            return;
        }
        sFrozen = false;
        if (sAxis == null) {
            applyOrientation(ActivityInfo.SCREEN_ORIENTATION_USER);
        } else {
            applyOrientation("portrait".equals(sAxis)
                    ? ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT
                    : ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        }
    }

    /**
     * Whether the display currently sits on the requested axis. A 180-degree
     * reverse orientation still counts as the same axis, which is exactly why
     * a frozen reverse view can be kept when a stream is entered again.
     */
    private static boolean currentOrientationMatchesAxis(Activity activity, String axis) {
        boolean portrait = activity.getResources().getConfiguration().orientation
                == Configuration.ORIENTATION_PORTRAIT;
        return "portrait".equals(axis) ? portrait : !portrait;
    }

    private static boolean isAutoRotateEnabled(Context context) {
        try {
            return Settings.System.getInt(context.getContentResolver(),
                    Settings.System.ACCELEROMETER_ROTATION, 0) == 1;
        } catch (Exception e) {
            return true;
        }
    }

    private boolean isAutoRotateEnabled() {
        return isAutoRotateEnabled(reactContext);
    }

    private void applyOrientation(final int orientation) {
        final Activity activity = getCurrentActivity();
        if (activity == null) {
            return;
        }
        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                activity.setRequestedOrientation(orientation);
            }
        });
    }

    /**
     * Re-apply the frozen rotation after a dialog / transient window has been
     * shown. Some system dialogs or transient activities can override an
     * activity's requested orientation; putting this back on resume and on
     * window-focus changes keeps the whole app on one direction. It is a no-op
     * while the switch is on or the lock is already in place.
     */
    public static void reapplyFrozenOrientation(Activity activity) {
        if (activity == null || !sFrozen || isAutoRotateEnabled(activity)) {
            return;
        }
        if (activity.getRequestedOrientation() != ActivityInfo.SCREEN_ORIENTATION_LOCKED) {
            activity.setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_LOCKED);
        }
    }

    /** React to the user flipping the system auto-rotate switch at any time. */
    private void registerAutoRotateObserver() {
        if (sAutoRotateObserver != null) {
            return;
        }
        final Context appContext = reactContext.getApplicationContext();
        sAutoRotateObserver = new ContentObserver(new Handler(Looper.getMainLooper())) {
            @Override
            public void onChange(boolean selfChange) {
                FullScreenManager mgr = sInstance;
                if (mgr == null) {
                    return;
                }
                // Switch flipped OFF while the picture may be reversed 180°:
                // freeze the rotation we have now, never snap back to the
                // axis' default upright direction.
                if (!isAutoRotateEnabled(appContext) && !sFrozen) {
                    sFrozen = true;
                    mgr.applyOrientation(ActivityInfo.SCREEN_ORIENTATION_LOCKED);
                    return;
                }
                mgr.applyGlobalOrientation();
            }
        };
        Uri uri = Settings.System.getUriFor(Settings.System.ACCELEROMETER_ROTATION);
        reactContext.getContentResolver().registerContentObserver(uri, false, sAutoRotateObserver);
    }

    @Override
    public void onCatalystInstanceDestroy() {
        if (sAutoRotateObserver != null) {
            try {
                reactContext.getContentResolver().unregisterContentObserver(sAutoRotateObserver);
            } catch (Exception ignored) {
            }
            sAutoRotateObserver = null;
        }
        if (sInstance == this) {
            sInstance = null;
        }
        // sAxis / sFrozen are intentionally kept: the direction is a
        // process-wide state and must survive a JS reload.
        super.onCatalystInstanceDestroy();
    }

    @ReactMethod
    public void onFullScreen() {
        UiThreadUtil.runOnUiThread(
                new Runnable() {
                    @Override
                    public void run() {
                        getCurrentActivity().getWindow().getDecorView().setSystemUiVisibility(
                                View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                                        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                                        | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                                        | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION // hide nav bar
                                        | View.SYSTEM_UI_FLAG_FULLSCREEN // hide status bar
                                        | View.SYSTEM_UI_FLAG_IMMERSIVE
                        );
                    }
                }
        );

    }



    @ReactMethod
    public void offFullScreen() {
        UiThreadUtil.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                getCurrentActivity().getWindow().getDecorView().setSystemUiVisibility(
                        View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                );
            }
        });

    }

    @ReactMethod(isBlockingSynchronousMethod=true)
    public String getWebViewVersion() {
        String version = "";
        try {
            PackageInfo infos = WebView.getCurrentWebViewPackage();
            if (infos != null) {
                version = infos.versionName;
            }
            return version;
        } catch (Exception e) {
            return "";
        }
    }

    private static InputDevice.MotionRange getMotionRangeForJoystickAxis(InputDevice dev, int axis) {
        InputDevice.MotionRange range;

        // First get the axis for SOURCE_JOYSTICK
        range = dev.getMotionRange(axis, InputDevice.SOURCE_JOYSTICK);
        if (range == null) {
            // Now try the axis for SOURCE_GAMEPAD
            range = dev.getMotionRange(axis, InputDevice.SOURCE_GAMEPAD);
        }

        return range;
    }

    @ReactMethod(isBlockingSynchronousMethod=true)
    public WritableMap getDeviceInfos() {
        WritableMap params = Arguments.createMap();

        String androidVer = android.os.Build.VERSION.RELEASE;
        int apiVer = Build.VERSION.SDK_INT;
        String kernalVer = System.getProperty("os.version");
        String factor = Build.MANUFACTURER;
        String model = Build.MODEL;
        if (model != null) {
            model = model.trim().replaceAll("\\s*", "");
        } else {
            model = "";
        }

        String webviewVer = getWebViewVersion();

        Vibrator deviceVibrator = (Vibrator) reactContext.getSystemService(Context.VIBRATOR_SERVICE);
        boolean devVibrator = deviceVibrator.hasVibrator();

        List<InputDevice> ids = new ArrayList<>();
        int[] deviceIds = InputDevice.getDeviceIds();
        WritableArray devArr = Arguments.createArray();

        for (int deviceId : deviceIds) {
            InputDevice dev = InputDevice.getDevice(deviceId);
            int sources = dev.getSources();
            if (((sources & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD)
                    || ((sources & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK)) {
                if (getMotionRangeForJoystickAxis(dev, MotionEvent.AXIS_X) != null &&
                        getMotionRangeForJoystickAxis(dev, MotionEvent.AXIS_Y) != null) {
                    WritableMap obj = Arguments.createMap();

                    obj.putString("name", dev.getName());

                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                        String sensor = "";
                        if (dev.getSensorManager().getDefaultSensor(Sensor.TYPE_ACCELEROMETER) != null) {
                            sensor = " + Accelerator";
                        }
                        if(dev.getSensorManager().getDefaultSensor(Sensor.TYPE_GYROSCOPE) != null) {
                            sensor = " + Gyroscope";
                        }
                        obj.putString("sensor", sensor);
                    } else {
                        obj.putString("sensor", "lowThanAndroid12");
                    }

                    String vid = dev.getVendorId()+"_"+dev.getProductId()
                            +"\t    ["+String.format("%04x", dev.getVendorId())+"_"+String.format("%04x", dev.getProductId())+"]";
                    obj.putString("VID_PID", vid);

                    obj.putBoolean("rumble", dev.getVibrator().hasVibrator());

                    obj.putString("details", dev.toString());

                    devArr.pushMap(obj);
                }
            }
        }

        params.putString("androidVer", androidVer);
        params.putInt("apiVer", apiVer);
        params.putString("kernelVer", kernalVer);
        params.putString("factor", factor);
        params.putString("model", model);
        params.putString("webviewVer", webviewVer);
        params.putBoolean("devVibrator", devVibrator);
        params.putArray("devs", devArr);

        return params;
    }
}
