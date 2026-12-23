package com.xstreaming;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;

import androidx.annotation.Nullable;

import com.facebook.react.bridge.ActivityEventListener;
import com.facebook.react.bridge.BaseActivityEventListener;
import com.facebook.react.bridge.Promise;
import com.facebook.react.bridge.ReactApplicationContext;
import com.facebook.react.bridge.ReactContextBaseJavaModule;
import com.facebook.react.bridge.ReactMethod;
import com.facebook.react.bridge.UiThreadUtil;

import com.facebook.react.bridge.Arguments;
import com.facebook.react.bridge.WritableMap;
import com.xstreaming.framegen.Lsfg31Backend;
import com.xstreaming.framegen.LsfgAsset;
import com.xstreaming.framegen.LsfgRuntime;

import java.io.InputStream;

public final class FrameGenAssetModule extends ReactContextBaseJavaModule {
    private static final int IMPORT_REQUEST_CODE = 7312;

    private final ReactApplicationContext reactContext;
    private Promise importPromise;

    private final ActivityEventListener activityEventListener = new BaseActivityEventListener() {
        @Override
        public void onActivityResult(
                Activity activity,
                int requestCode,
                int resultCode,
                @Nullable Intent data
        ) {
            if (requestCode != IMPORT_REQUEST_CODE) {
                return;
            }
            Promise promise = importPromise;
            if (promise == null) {
                return;
            }
            if (resultCode != Activity.RESULT_OK || data == null || data.getData() == null) {
                importPromise = null;
                promise.reject("USER_CANCEL", "User canceled");
                return;
            }
            Uri uri = data.getData();
            new Thread(() -> importDll(uri, promise), "xstreaming-dll-import").start();
        }
    };

    FrameGenAssetModule(ReactApplicationContext context) {
        super(context);
        reactContext = context;
        context.addActivityEventListener(activityEventListener);
    }

    @Override
    public String getName() {
        return "FrameGenAssetModule";
    }

    @ReactMethod
    public void isLosslessDllImported(boolean legacy, Promise promise) {
        promise.resolve(LsfgRuntime.available(reactContext, legacy));
    }

    @ReactMethod
    public void getModelFiles(Promise promise) {
        WritableMap files = Arguments.createMap();
        boolean steam = LsfgRuntime.imported(reactContext, LsfgAsset.V4);
        files.putBoolean("steam", steam);
        files.putBoolean("classic", steam && LsfgAsset.hasClassic(LsfgRuntime.asset(reactContext, LsfgAsset.V4)));
        files.putBoolean("dedicated", LsfgRuntime.imported(reactContext, LsfgAsset.V31));
        files.putString("preference", LsfgRuntime.preference(reactContext).name());
        promise.resolve(files);
    }

    @ReactMethod
    public void setBackend31(String name, Promise promise) {
        try {
            Lsfg31Backend backend = Lsfg31Backend.valueOf(name);
            reactContext.getSharedPreferences("lsfg", Context.MODE_PRIVATE)
                    .edit().putString("backend31", backend.name()).apply();
            promise.resolve(null);
        } catch (IllegalArgumentException e) {
            promise.reject("INVALID_BACKEND", e);
        }
    }

    @ReactMethod
    public void importLosslessDll(Promise promise) {
        Activity activity = getCurrentActivity();
        if (activity == null || activity.isFinishing()) {
            promise.reject("NO_ACTIVITY", "Current activity is unavailable");
            return;
        }
        if (importPromise != null) {
            promise.reject("IMPORT_IN_PROGRESS", "A DLL import is already in progress");
            return;
        }
        importPromise = promise;
        try {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            intent.setType("*/*");
            activity.startActivityForResult(intent, IMPORT_REQUEST_CODE);
        } catch (Exception e) {
            importPromise = null;
            promise.reject("OPEN_DOCUMENT_FAILED", e.getMessage(), e);
        }
    }

    private void importDll(Uri uri, Promise promise) {
        try {
            final LsfgAsset asset;
            try (InputStream input = reactContext.getContentResolver().openInputStream(uri)) {
                if (input == null) throw new IllegalStateException("Unable to read selected file");
                asset = LsfgAsset.install(input, LsfgRuntime.asset(reactContext, LsfgAsset.V4).getParentFile());
            }
            if (asset == null) throw new ImportFailure("INCOMPATIBLE_LSFG_FILE", "Unrecognized LSFG file");
            UiThreadUtil.runOnUiThread(() -> {
                importPromise = null;
                promise.resolve(asset.file);
            });
        } catch (Exception e) {
            String code = e instanceof ImportFailure
                    ? ((ImportFailure) e).code
                    : "DLL_IMPORT_FAILED";
            UiThreadUtil.runOnUiThread(() -> {
                importPromise = null;
                promise.reject(code, e.getMessage(), e);
            });
        }
    }

    private static final class ImportFailure extends Exception {
        final String code;

        ImportFailure(String code, String message) {
            super(message);
            this.code = code;
        }
    }

}
