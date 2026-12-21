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
    private LsfgAsset importAsset;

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
            LsfgAsset asset = importAsset;
            if (promise == null || asset == null) {
                return;
            }
            if (resultCode != Activity.RESULT_OK || data == null || data.getData() == null) {
                importPromise = null;
                importAsset = null;
                promise.reject("USER_CANCEL", "User canceled");
                return;
            }
            Uri uri = data.getData();
            new Thread(() -> importDll(uri, asset, promise), "xstreaming-dll-import").start();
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
        promise.resolve(LsfgRuntime.imported(reactContext, LsfgAsset.forModel(legacy)));
    }

    @ReactMethod
    public void getImportedDllName(Promise promise) {
        StringBuilder names = new StringBuilder();
        for (LsfgAsset a : LsfgAsset.values()) if (LsfgRuntime.imported(reactContext, a)) {
            if (names.length() > 0) names.append(" · ");
            names.append(a.file);
        }
        promise.resolve(names.toString());
    }

    @ReactMethod
    public void importLosslessDll(boolean legacy, Promise promise) {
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
        importAsset = LsfgAsset.forModel(legacy);
        try {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            intent.setType("*/*");
            activity.startActivityForResult(intent, IMPORT_REQUEST_CODE);
        } catch (Exception e) {
            importPromise = null;
            importAsset = null;
            promise.reject("OPEN_DOCUMENT_FAILED", e.getMessage(), e);
        }
    }

    private void importDll(Uri uri, LsfgAsset asset, Promise promise) {
        File temporary = null;
        try {
            String name = getDisplayName(uri);
            if (name != null && !asset.file.equalsIgnoreCase(name)) {
                throw new ImportFailure("WRONG_LSFG_FILE", asset.file);
            }
            File destination = LsfgRuntime.asset(reactContext, asset);
            File parent = destination.getParentFile();
            if (!parent.isDirectory() && !parent.mkdirs()) {
                throw new IllegalStateException("Unable to create private frame generation directory");
            }

            temporary = File.createTempFile(asset.slot, ".importing", parent);
            try (InputStream input = reactContext.getContentResolver().openInputStream(uri);
                 FileOutputStream output = new FileOutputStream(temporary)) {
                if (input == null) {
                    throw new IllegalStateException("Unable to read selected file");
                }
                byte[] buffer = new byte[64 * 1024];
                long total = 0;
                int read;
                while ((read = input.read(buffer)) != -1) {
                    if ((total += read) > LsfgAsset.MAX_FILE_SIZE) {
                        throw new IllegalArgumentException("Selected DLL is larger than 64 MiB");
                    }
                    output.write(buffer, 0, read);
                }
                output.getFD().sync();
            }
            if (!asset.acceptsStoredSize(temporary.length())) {
                throw new IllegalArgumentException("Selected DLL is empty");
            }
            if (!asset.acceptsContents(temporary)) {
                throw new ImportFailure("INCOMPATIBLE_LSFG_FILE", asset.file);
            }
            // Never replace a working import on failure.
            android.system.Os.rename(temporary.getPath(), destination.getPath());
            UiThreadUtil.runOnUiThread(() -> {
                importPromise = null;
                importAsset = null;
                promise.resolve(asset.file);
            });
        } catch (Exception e) {
            //noinspection ResultOfMethodCallIgnored
            if (temporary != null) temporary.delete();
            String code = e instanceof ImportFailure
                    ? ((ImportFailure) e).code
                    : "DLL_IMPORT_FAILED";
            UiThreadUtil.runOnUiThread(() -> {
                importPromise = null;
                importAsset = null;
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
}
