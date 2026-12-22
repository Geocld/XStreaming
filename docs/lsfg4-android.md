# Android LSFG 3.1 and 4.0

## Import and upgrade

Use native streaming on Android 10 or later. LSFG requires your own copy of [Lossless Scaling on Steam](https://store.steampowered.com/app/993090/). WFG works without either file.

### Find the DLL on your PC

1. In the Steam Library, right-click **Lossless Scaling**. Open **Properties → Game Versions & Betas** if you need to [switch branches](https://partner.steamgames.com/doc/store/application/branches?l=english).
   - Start with the **default Steam release**. Its `Lossless.dll` can provide both LSFG 4.0 and Classic 3.1. The app checks which resources are present.
   - For the dedicated 3.1 Vulkan path, optionally copy `lsfg-vk.dll` from the `lsfg-vk` branch. Save the first file before switching branches. Steam replaces the installed files when the branch changes.
2. Wait for Steam to finish updating. Right-click **Lossless Scaling → Manage → Browse local files**. A typical Windows path is `C:\Program Files (x86)\Steam\steamapps\common\Lossless Scaling`. Steam opens the correct folder even if you installed it on another drive.
3. Copy `Lossless.dll` to **Downloads** on Android. If you already use `lsfg-vk.dll`, you can keep it.

### Import on Android

Open **Settings → Smart frame generation → LSFG model files**. Tap **Import model file** and select the DLL in Downloads. The app identifies the file by its contents. Each card shows the models available for that file. A check mark means the file has been imported. Reimporting a file replaces only the matching type.

Open **Smart frame generation → LSFG model** to choose 4.0 or 3.1 and save. If the Steam file shows **4.0 · 3.1 Classic**, that file alone is enough for both models.

With **3.1** selected, expand **Advanced LSFG settings** to choose the backend.

| Choice | What happens on startup |
| --- | --- |
| Auto (recommended) | Uses the available path. With both files, tries Vulkan first. If Vulkan initialization fails and the session can safely retry, tries Classic once. |
| Vulkan | Requires the dedicated `lsfg-vk.dll`. |
| Classic | Requires a compatible `Lossless.dll` with both models. Uses FP32. |

Manual choices stay fixed. The performance overlay shows which backend started. An automatic fallback keeps your saved preference intact. Selecting 4.0 hides this setting and always uses `Lossless.dll`.

### If import fails

- **Unrecognized file** — check that you copied the complete DLL. Renaming an unrelated file will not work. An invalid import leaves previously installed files intact.
- **Incompatible 4.0 file** — an older `Lossless.dll` may contain only LSFG 3.x resources. Update the default branch, copy the file again and choose the new copy on Android. The Windows file version can differ from the model version. You do not need to match a Steam build ID.
- **Imported successfully but no generated frames** — check the active preset and performance panel during gameplay. Import checks the file. GPU compatibility is checked when streaming starts.

The importer looks for resources 401–432 for 4.0, then 255–279 for Classic in the same file. A 3.1-only legacy Steam DLL is unsupported. Dedicated 3.1 files have a separate SPIR-V resource layout. The native parser validates PE resources and shader metadata without loading or executing Windows code.

## Which controls appear?

Switch engines in **Settings → Smart frame generation → Frame generation engine**. Hidden settings retain their values. The model selector describes the trade-off. 4.0 typically produces fewer artifacts during motion and uses more GPU time. 3.1 is often lighter and can show more ghosting. Actual performance depends on the device and backend.

| Engine | Input FPS | Multiplier | Edge protection | Precision and preprocessing |
| --- | --- | --- | --- | --- |
| WFG Balanced / Fast | Auto or manual | Fixed 2× | Hidden | Hidden |
| LSFG 3.1 Vulkan | Auto or manual | Auto or 2×–4× | Off / Lite / Full | Selectable |
| LSFG 3.1 Classic | Auto or manual | Auto or 2×–4× | Off / On | Fixed FP32 and Original |
| LSFG 4.0 | Auto or manual | Auto or 2×–4× | Off / On | Selectable, subject to GPU support |

WFG does not need a model file. Switch back to LSFG to manage files, presets and optical flow quality. If automatic startup falls back to Classic, the in-stream controls follow the running backend.

## Quick setup

Select **LSFG model** in Smart frame generation or open **Advanced LSFG settings** in the stream menu. The default model is 3.1. FP16 is requested by default. The overlay shows the precision and preprocessing path in use. Dedicated 3.1 supports FP16 via the Vulkan 1.1 half precision extension. 4.0 uses mixed FP16 on supported Vulkan 1.2+ devices and FP32 on Vulkan 1.1.

After import, choose **Smart frame generation → LSFG preset**, save and enable **Smart frame generation**. The presets select LSFG, automatic input detection, fixed 2×, automatic preprocessing and FP16 where supported. They preserve the enable switch, resolution and FSR settings.

| Preset | Model | Optical flow | Edge protection |
| --- | --- | --- | --- |
| Compatibility | 3.1 | 75% | Lite |
| Balanced | 4.0 | 85% | Off |
| Quality | 4.0 | 100% | On |

When only one model is available with the selected backend, the recommendation follows that model. Otherwise it uses the last measured 4.0 2× processing and queue times in this app process, or the reported Vulkan version before a sample is available. It favors Compatibility for overload or Vulkan below 1.2 and Balanced otherwise. This is a starting point, not a compatibility test. No preset is applied automatically.

For a known 30 FPS game, you can set input to 30 FPS after choosing the preset. A manual override shows as Custom. If the performance panel reports slow processing or queue delays, the app temporarily reduced the multiplier and will retry. At 60 FPS the input budget is 16.7 ms, versus 33.3 ms at 30 FPS. A refresh-rate message means Auto selected 1× because the screen cannot show twice the input rate. Initialization failures are reported separately.

## Device selection

Classic 3.1 uses FP32 and Original preprocessing even when FP16 or Tiled is selected. A saved Lite or Full preference appears as On for Classic and 4.0. Check the overlay for **LSFG 3.1 Classic FP32**.

Classic 3.1 and 4.0 need a compute queue, robustBufferAccess, shaderStorageImageExtendedFormats, shaderStorageImageWriteWithoutFormat, vulkanMemoryModel, compatible RGBA8 Android hardware buffers and foreign queue support. Vulkan 1.2 and newer use SPIR-V 1.5. Vulkan 1.1 needs VK_KHR_spirv_1_4, VK_KHR_shader_float_controls and VK_KHR_vulkan_memory_model and uses SPIR-V 1.4. Missing capabilities trigger an on-screen error and ordinary playback. WFG has its own requirements.

## Playback

Frame generation is opt-in. Input auto-detection and multiplier selection are independent. For repeatable tests use 30 FPS input, fixed 2× and Performance. Performance, Balanced and Quality use 75%, 85% and 100% optical flow resolution respectively. All three preserve the original stream dimensions. If the screen refresh rate divided by the input rate is below two, automatic multiplier selection uses 1×. GPU overload can also reduce a fixed multiplier, which the overlay reports as a transition such as 2× → 1×.

XStreaming exports decoded frames through Android hardware buffers. The Classic and 4.0 adapter records commands for two banks of outputs, so the presenter can finish reading one bank while the next is generated. Timestamps and queue sequence numbers prevent blending across gaps. Edge protection is off by default. In dedicated 3.1, Lite reuses forward motion to repair displaced background pixels. Full retains the original foreground correction and local reverse prediction. On the dual-model build, guard value 1 selects Full on dedicated 3.1. If upgrading from a preview that used the separate FrameFlow guard setting, recheck your guard preference. In 4.0 it conservatively corrects stable edges that agree in both source frames. Disable it first when testing frame pacing.

## Verification

Use [the standalone motion test](https://github.com/AreChen/LSFG4-VK/blob/main/docs/testing.md) to verify output positions separately from frame pacing. The Android app uses its own AHB adapter with the same graph and compiler. In a real session, check the active multiplier and generated FPS after at least 30 seconds. Compare those numbers with visible motion and report the resolution, input FPS setting, display refresh, quality and device. Do not share proprietary files or full logs.

## LSFG 4.0 performance checks

The first pass can use 32 × 32 or 16 × 16 workgroups. The Android adapter measures the two paths at startup using only private images. When both are supported, the smaller workgroup must save more than 15% in the probe. The model and flow resolution do not change. Device limits alone do not predict which path is faster.

At 720p and 75% flow on OnePlus 8 (Adreno 650, Vulkan 1.1.128), the median time per complete GPU pair fell from 109.87 to 74.92 ms. Xbox home streaming initialized successfully but could not sustain 30 to 60 FPS. On Adreno 840 the same change raised the median from 7.03 to 8.10 ms. Automatic selection kept the faster implementation on each. Both passed the 512 × 320 motion checks at 2×, 3× and 4×.

## In-stream controls and timing

Open **Smart frame generation** in the stream menu to select a preset, input cadence or multiplier. Open **Advanced LSFG settings** for model, quality, precision, edge protection and preprocessing. The top-level entry shows the selected model and multiplier. Use Back to return to the main controls. Disconnect stays below the scrolling list on all three pages. For WFG input controls and test procedures see [the comparison guide](frameflow-android.md).

The Android 4.0 adapter compiles independent kernels in parallel and stores the Vulkan driver's pipeline cache in private Android code cache storage. A change of precision, driver or app version, or eviction of the cache, can require another cold start. The adapter validates driver, device and cache identity and still verifies the imported model. It submits the input transfer and inference on the same queue before retiring the transfer fence. Input lifetime and the original output deadlines are preserved. The final window path still uses CPU copies.

At 2×, when the estimated pair time is at least one input interval and the pending frame has already waited more than a quarter interval, the worker can advance history without generating a late prediction. A fresh pair can resume interpolation immediately.

### Adreno 7xx measurements

On-device replay sent 121 synthetic moving-block inputs at 30 FPS through Android hardware buffers, Vulkan and the app's window output to ImageReader. Each run lasted about four seconds. There were 120 possible midpoints. The table counts generated submissions, including startup and tail effects. It does not measure unique frames scanned out by the panel. All runs used 1080p, 2×, 75% flow, automatic preprocessing and no guard.

| Device | 4.0 precision | Intermediate frames per run |
| --- | --- | --- |
| OnePlus PJA110, Adreno 740, before scheduling changes | FP32 | 63, 61, 13, 71, 58, 42 |
| Same device after scheduling changes | FP32 | 109, 116, 101, 112, 115, 116, 111, 99, 115, 111, 107 |
| Same device after scheduling changes | Mixed FP16 | 2, 0 |
| Galaxy S24 Ultra SM-S9280, Adreno 750 | FP32 | 119, 119 |
| Same Samsung phone | Mixed FP16 | 119, 119 |

On the 740, the mean FP32 queue wait across runs fell from 18.51 to 2.47 ms. The previous build initialized in about 2.9 s. One uncached run took 1.80 s after parallelization, and cached runs took 0.20–0.29 s. A separate unpaced Vulkan replay of the same pattern measured 28.70 ms median GPU time at FP32 and 48.44 ms at mixed FP16. Try FP32 at 1080p on this device. At 720p, mixed FP16 delivered 116–119 midpoints. The 740 measurements preceded the menu-only update. The 750 was tested on the final menu build. These are short samples with no GPU frequency lock.

The final build was also exercised with Xbox home streaming on the Samsung phone in Red Dead Redemption 2. The main menu, precision changes, controller navigation, virtual controls and disconnection were checked. A tester confirmed playback on the HONOR YLP-W00 tablet. Neither session was used to estimate sustained display FPS.

## Dedicated LSFG 3.1 preprocessing

With **3.1 Vulkan** selected, leave **Preprocessing** on **Auto**. At startup the app times the Original and Tiled luminance passes on the current GPU. The performance panel shows the selected path. Choosing **Original** or **Tiled** skips this measurement. The separate 3.1 backend preference controls which DLL is used. Classic always uses Original.

The probe runs on cleared internal textures before the first frame. After warming up both kernels it alternates their order over three pairs, using at most 12 by 8 workgroups per pass. Tiled uses 16 by 16 threads. Auto selects it when its median GPU time is below 85% of Original. A small difference in this pass may disappear in the complete frame. Auto keeps Original when timestamps are unavailable or invalid, or the optional Tiled kernel cannot be created.

In a 60-pair 720p running sequence at 75% flow, 2×, FP16, median submit-to-completion time fell from 37.51 to 25.02 ms on Adreno 650 and rose from 2.04 to 2.26 ms on Adreno 840. These exclude upload, readback and display. On Adreno 650 the mean absolute RGB error 4–24 pixels outside the runner changed from 10.11494 to 10.11510. Enabling protection with Tiled reduced this to 9.43464 but increased the median to 45.75 ms. The 4.0 measurements above use GPU timestamps and a different workload.
