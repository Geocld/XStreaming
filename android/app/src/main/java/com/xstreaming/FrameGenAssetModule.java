package com.xstreaming;

import android.app.Activity;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;

import androidx.annotation.Nullable;

import com.facebook.react.bridge.ActivityEventListener;
import com.facebook.react.bridge.BaseActivityEventListener;
import com.facebook.react.bridge.Promise;
import com.facebook.react.bridge.ReactApplicationContext;
import com.facebook.react.bridge.ReactContextBaseJavaModule;
import com.facebook.react.bridge.ReactMethod;
import com.facebook.react.bridge.UiThreadUtil;

import com.xstreaming.framegen.LsfgAsset;
import com.xstreaming.framegen.LsfgRuntime;

import java.io.File;
import java.io.FileOutputStream;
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
            importPromise = null;
            if (promise == null) {
                return;
            }
            if (resultCode != Activity.RESULT_OK || data == null || data.getData() == null) {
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

    @Override
    public java.util.Map<String, Object> getConstants() {
        return java.util.Collections.singletonMap("frameFlowAvailable", BuildConfig.FRAMEFLOW_AVAILABLE);
    }

    @ReactMethod
    public void isLosslessDllImported(Promise promise) {
        File dll = LsfgRuntime.asset(reactContext);
        promise.resolve(dll.isFile() && dll.length() > 0);
    }

    @ReactMethod
    public void getImportedDllName(Promise promise) {
        File dll = LsfgRuntime.asset(reactContext);
        promise.resolve(dll.isFile() && dll.length() > 0 ? dll.getName() : "");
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
        File temporary = null;
        try {
            String name = LsfgAsset.canonicalName(getDisplayName(uri));
            boolean direct = LsfgAsset.VULKAN.equals(name);
            File destination = LsfgRuntime.asset(reactContext, name);
            File parent = destination.getParentFile();
            if (!parent.isDirectory() && !parent.mkdirs()) {
                throw new IllegalStateException("Unable to create private frame generation directory");
            }

            temporary = File.createTempFile(name, ".importing", parent);
            try (InputStream input = reactContext.getContentResolver().openInputStream(uri);
                 FileOutputStream output = new FileOutputStream(temporary)) {
                if (input == null) {
                    throw new IllegalStateException("Unable to read selected file");
                }
                byte[] buffer = new byte[64 * 1024];
                int read;
                while ((read = input.read(buffer)) != -1) {
                    output.write(buffer, 0, read);
                }
                output.getFD().sync();
            }
            if (temporary.length() == 0) {
                throw new IllegalArgumentException("Selected DLL is empty");
            }
            if (!LsfgAsset.matchesLayout(name, LsfgRuntime.sha256(temporary))) {
                throw new IllegalArgumentException(direct
                        ? "Unsupported lsfg-vk.dll (expected Steam build 24979361)"
                        : "Keep the original filename lsfg-vk.dll");
            }
            // Atomic replacement within the private directory. A failed import
            // leaves the installed file and its cache intact.
            android.system.Os.rename(temporary.getPath(), destination.getPath());
            if (!direct) clearShaderCache();
            reactContext.getSharedPreferences("lsfg", 0).edit()
                    .putBoolean("useVulkanDll", direct).apply();
            UiThreadUtil.runOnUiThread(() -> promise.resolve(true));
        } catch (Exception e) {
            //noinspection ResultOfMethodCallIgnored
            if (temporary != null) temporary.delete();
            UiThreadUtil.runOnUiThread(() ->
                    promise.reject("DLL_IMPORT_FAILED", e.getMessage(), e));
        }
    }

    private String getDisplayName(Uri uri) {
        try (Cursor cursor = reactContext.getContentResolver().query(
                uri,
                new String[]{OpenableColumns.DISPLAY_NAME},
                null,
                null,
                null
        )) {
            if (cursor != null && cursor.moveToFirst()) {
                int column = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (column >= 0) {
                    return cursor.getString(column);
                }
            }
        }
        return null;
    }

    private void clearShaderCache() {
        File cache = new File(reactContext.getFilesDir(), "spirv");
        deleteRecursively(cache);
    }

    private void deleteRecursively(File file) {
        File[] children = file.listFiles();
        if (children != null) {
            for (File child : children) {
                deleteRecursively(child);
            }
        }
        //noinspection ResultOfMethodCallIgnored
        file.delete();
    }
}
