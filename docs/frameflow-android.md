# Frame generation in the Android native player

## Testing the two backends

1. Select the native player and turn on frame generation. Set input FPS to Auto. Use a scene with steady motion. A game can render its menu at 60 FPS and its gameplay at 30 FPS while the stream stays at 60 FPS.
2. For FrameFlow, import your own supported `lsfg-vk.dll` in Display settings, select LSFG and use 2×. See the [supported build and GPU requirements](../README.md). If the same file is already imported, keep it. The performance panel should report **FrameFlow VK**.
3. During the stream, open the quick menu and turn on **FrameFlow · Edge guard**. The panel should report **FrameFlow VK + Edge**. This option starts off. Changing it restarts the interpolation context and briefly resets the input history. It only affects the Vulkan DLL.
4. Repeat with WFG Balanced. WFG needs no DLL and generates one intermediate frame per input pair. Try Auto, manual 30 and manual 60. Allow time to re-detect the cadence after switching. Keep the same scene, screen refresh policy and scaling settings across runs.
5. If initialization fails, share a screenshot of the error and the device and Android version. Redact personal information. Keep the DLL, game captures and full logs private.

Frame generation itself defaults to off. The first LSFG selection defaults to 2× with automatic input detection. The original `Lossless.dll` uses the existing LSFG Android backend. WebView streaming does not use this pipeline.

## Implementation

The [FrameFlow-VK](https://github.com/AreChen/FrameFlow-VK) source snapshot in [frameflow](../android/app/src/main/cpp/frameflow) includes the Android build files, the layered edge pass and a local reverse prediction. The guard uses foreground and background motion candidates and checks a limited region in reverse. It costs extra GPU time and memory and cannot reliably reconstruct all newly visible detail. It can still leave bright fragments near a silhouette. Enable it per device.

The Vulkan adapter uses a separate shared library to isolate the system Vulkan loader from volk. It reuses command buffers and tries direct output to compatible Android hardware buffers. Incompatible output buffers use a GPU copy. Input Images stay acquired while the native reader needs them, including during teardown. Vulkan 1.1 is eligible when the loader, device, external memory extensions, storage image formats, descriptors and workgroups meet the requirements. FP16 is optional. An initialization failure leaves ordinary playback available.

WFG uses the capture timeline for each sample, including across input mode changes. At 30 FPS it aims to separate the midpoint and original submissions by half a frame period. The wait is interruptible and bounded by the frame deadline. A late midpoint may be skipped. The original can be submitted up to about 16.7 ms later than with back-to-back submissions. This is a pacing tradeoff. The end-to-end input latency has not been measured. The 60 FPS submission policy is unchanged.

## Building and checking

Use the normal Android build with an NDK that includes `glslc`. The app includes the host code and PicoSHA2 sources. No additional checkout, environment variables, DLL or extracted shaders are needed at build time. The four project-authored compute shaders compile locally for Vulkan 1.1. See [provenance and licenses](../android/app/src/main/cpp/frameflow/NOTICE.md). For development, pass `-PframeFlow=false` to Gradle to build the previous Vulkan DLL host without the edge option.

For timing, collect actual presentation timestamps on the visible SurfaceView via SurfaceFlinger. Compare the interval distribution, including P95 and alternating short/long gaps. Generated and posted counters alone cannot show which frames reached the display or how long they remained visible. For quality, feed both backends the same frames, hold out alternating originals as references and compare the same contour regions. This doubles the motion between input frames. Evaluate normal-speed panning separately.
