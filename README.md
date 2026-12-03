<p align="center">
  <a href="https://github.com/Geocld/XStreaming">
    <img src="https://raw.githubusercontent.com/Geocld/XStreaming/main/images/logo.png" width="258">
  </a>
</p>

<p align="center">
  Open source Xbox streaming client that allows you to stream Xbox and play xCloud anytime, supporting Android/iOS.
</p>

**English** | [中文](./README.zh_CN.md)

## Intro

XStreaming is an open-source mobile client for xCloud and Xbox home streaming, great inspired by [Greenlight](https://github.com/unknownskl/greenlight).

> DISCLAIMER: XStreaming is not affiliated with Microsoft, Xbox. All rights and trademarks are property of their respective owners.

## Fork note

> **This repository is a personal fork of upstream [XStreaming](https://github.com/Geocld/XStreaming), not the official build.** It is synced with upstream `main` through `f85fd08`; the enhancements below are not maintained by the original authors, so please report related issues to this fork's maintainer.

Upstream frame generation assumes a 60fps input stream. When streaming a 30fps game, however, the server duplicates every frame into two to reach 60fps (`A A B B`). LSFG cannot tell duplicate frames from real ones, so it interpolates the duplicates too — producing useless in-between frames and flooding the pacing queue. In practice this is **worse than leaving frame generation off**.

The latest upstream version includes a basic **30 FPS frame-generation input mode** that filters duplicate frames before they reach LSFG, so 30fps games get a genuine 30→60 interpolation. This fork syncs that implementation and additionally keeps the in-stream quick toggle, global orientation handling, portrait fixes and co-installable build:

- **Alternate-frame drop**: the ImageReader callback in `RTCFrameGenVideoView` drops every second stream frame, feeding LSFG only clean 30fps real frames.
- **Timestamp sync**: `videoFps=30` steps synthetic timestamps at 33.33ms, so the C++ pacing loop computes cadence from a 30fps input.
- **Anti-artifact gate off**: the anti-artifact luma-delta threshold was tuned for the 60fps duplicate stream (near-zero delta between adjacent frames). Real frames 33ms apart trip that threshold and suppress **every** generated frame (HUD shows `60+0`). The gate is disabled automatically in 30fps mode.
- **Manual toggle**: the default 60 FPS keeps upstream behavior untouched; enable this only via `Settings → Display → Frame Generation Input FPS → 30 FPS`.

### In-stream quick toggles

Long-press the Menu button (or tap the floating menu icon) during a stream to switch **live, without reconnecting**:

- 🎞️ **Frame-gen input FPS**: flip 60 / 30 FPS; shares the same setting as the settings page.
- The performance-panel toggle now persists, so it stays visible on the next stream entry.
- In native portrait mode, the Back button (or tapping the loading spinner) now opens the quick settings too; use "Disconnect" in the menu to leave the stream.

### Native portrait mode fixes

- **True fullscreen**: portrait mode no longer shows the Android status bar (which used to cover the top HUD); both orientations are now immersive fullscreen.
- **Perf panel in portrait**: portrait mode used to hide the performance panel entirely; it now shows the stats in a black strip at the top without covering the game image. Long rows wrap onto centered lines.

### Orientation follows the system auto-rotate switch

**There is no in-app toggle.** A stream locks its axis (landscape or native portrait), and whether the picture may flip 180° with the device is decided entirely by the system "Auto-rotate screen" setting: on → the accelerometer picks normal or reverse within that axis, off → the picture stays where it is.

The orientation state is **global** (process-wide, kept natively) and shared by every page, the quick settings, dialogs and stream sessions: once the system switch is off, the locked direction - including a 180° reversed one - persists when you **leave a stream, re-enter one, get a dialog/prompt, or a page regains focus**. It no longer snaps back to upright; only turning the system switch back on resumes following the device. The home screens defer to the system (`SCREEN_ORIENTATION_USER`) while the switch is on and keep the same lock while it is off.

This fixes "turning auto-rotate off does nothing": `SCREEN_ORIENTATION_SENSOR*` (used by upstream and by orientation-locker's `unlockAllOrientations`) explicitly **ignores** that setting, and the stream's JS device-orientation listener hard-locked `LANDSCAPE` / `REVERSE_LANDSCAPE` on every sensor event regardless of it. The native side now reads `Settings.System.ACCELEROMETER_ROTATION`: sensor locks when enabled, and `SCREEN_ORIENTATION_LOCKED` when disabled so the current rotation is frozen instead of snapping back to upright. A `ContentObserver` re-applies the choice as soon as the system switch changes, and `MainActivity` re-asserts the lock on resume / window-focus changes so system dialogs cannot flip it back. The JS side only reports "stream entered / stream left" and never resets the direction on its own. Landscape, native portrait, Nano stream and the virtual-gamepad editor all share this path.

### Co-installable build

A new `fps30` product flavor uses the separate package id `com.xstreaming.fps30`, so it can be installed alongside the official build. Its launcher icon carries a yellow "30" badge.

```bash
cd android
./gradlew assembleFps30Release -PreactNativeArchitectures=arm64-v8a -PcargoBin=/path/to/cargo.exe
```

### How to verify

With the performance overlay enabled, the FPS readout should change from upstream's `60+60` (real + generated) to about **`30+30`** (60fps total).

Orientation check: with system auto-rotate on, turn the device upside down in a stream and confirm the picture follows. Turn auto-rotate off; the picture should stay in that direction. Leaving and re-entering a stream or opening a prompt must not change it. Turning auto-rotate back on should resume following the device.

> Note: this mode assumes the game renders at a native 30fps and the server duplicates to 60. Selecting 30 on a true 60fps game will discard real frames.

## iOS

`XStreaming` is now available on the Apple Store! Due to listing restrictions, it is named `PeaSyo` in the store. If you like this app, you can support us by purchasing it for the price of a cup of coffee.

<a href="https://apps.apple.com/us/app/peasyo/id6743263824">
    <img alt="Download on the App Store" src="https://raw.githubusercontent.com/Geocld/XStreaming/main/images/apple-store-badge.svg" style="height: 64px">
</a>

> XStreaming's code is fully open-source. You can build your own iOS version directly from the source code—simply fetch the code from the `ios` branch and compile it.

## HarmonyOS
`XStreaming` is now available on the HUAWEI App Gallery!

<a href="https://appgallery.huawei.com/app/detail?id=com.lijiahao.xstreamingoh" target="_blank">
    <img alt="Explore on App Gallery" src="https://raw.githubusercontent.com/Geocld/XStreaming/main/images/Huawei_AppGallery.png" style="height: 64px">
</a>


## Windows/MacOS/Linux(steamOS)

If you are looking for Windows/MacOS/Linux(steamOS) Xbox streaming application, you can use [XStreaming-desktop](https://github.com/Geocld/XStreaming-desktop) or [Greenlight](https://github.com/unknownskl/greenlight).

## Atmosphere on Nintendo Switch
The outstanding open-source project [LunarNX](https://github.com/thinkzhou/LunarNX) is highly recommended. It operates natively within the Atmosphere environment, offering support for both console streaming and xCloud, with a maximum output of 1080p HQ. The developer is currently in active iteration; contributions and interest are warmly welcomed.

## Features

- Stream video and audio from the Xbox One and Xbox Series S/X
- Support for 1080P/1080P(HQ) resolution
- AMD FidelityFX super resolution v1 [FSR 1]
- LSFG-based frame generation, enabling a 30fps -> 60fps and 60fps -> 120fps experience on Snapdragon devices.
- Support for virtual\OTG\bluetooth gamepad controls
- Support controller rumble
- Support Android TV
- Support rumble on xCloud without any proxy in some regions
- Dual render engines
- Archivements system
- IPv6

<img src="https://raw.githubusercontent.com/Geocld/XStreaming/main/images/game.png" width="400" />
<img src="https://github.com/Geocld/XStreaming/blob/main/images/home.png" width="400" /> <img src="https://raw.githubusercontent.com/Geocld/XStreaming/main/images/xcloud.png" width="400" /><img src="https://raw.githubusercontent.com/Geocld/XStreaming/main/images/settings1.png" width="400" />

## About Frame Generation
`XStreaming` frame generation is based on [LSFG-Android](https://github.com/FrankBarretta/LSFG-Android). You need to import a genuine `Lossless.dll` to use the full frame generation functionality. This project will not provide the `Lossless.dll` file. Please support genuine LSFG and obtain a genuine `Lossless.dll`.

## Compatibility

XStreaming v2 introduces a dual-rendering engine mechanism, ensuring compatibility with devices running WebView versions below 91. If the streaming interface displays a blank screen or becomes unresponsive, navigate to `Settings > Rendering Engine > Select Native` to switch to the Android native rendering engine for video playback.

## Local Development

### Requirements
- [React Native](https://reactnative.dev/) = 0.72.14
- [NodeJs](https://nodejs.org/) >= 20
- [Yarn](https://yarnpkg.com/) >= 1.22

### Steps to get up and running

Clone the repository:

```
git clone https://github.com/Geocld/XStreaming
cd XStreaming
```

Install dependencies:

```
yarn
```

Run development build:

```
npm run android
```

## Development document

1. [Auth](/docs/1.Auth.md)
2. [Web API](./docs/2.Web.md)
3. [Stream](./docs/3.Stream.md)

## Developers

XStreaming's development can not be without these Hackers. They contributed a lot of capabilities for XStreaming. Also, welcome to follow them! ❤️

<!-- readme: contributors -start -->
<table>
<tr>
    <td align="center">
        <a href="https://github.com/Geocld">
            <img src="https://avatars.githubusercontent.com/u/13679095?v=4" width="90;" alt="Geocld"/>
            <br />
            <sub><b>Geocld</b></sub>
        </a>
    </td>
    <td align="center">
        <a href="https://github.com/wtlucky">
            <img src="https://avatars.githubusercontent.com/u/2265430?v=4" width="90;" alt="wtlucky"/>
            <br />
            <sub><b>wtlucky</b></sub>
        </a>
    </td>
    <td align="center">
        <a href="https://github.com/TigerBeanst">
            <img src="https://avatars.githubusercontent.com/u/3889846?v=4" width="90;" alt="TigerBeanst"/>
            <br />
            <sub><b>TigerBeanst</b></sub>
        </a>
    </td>
    <td align="center">
        <a href="https://github.com/Sirherobrine23">
            <img src="https://avatars.githubusercontent.com/u/50121801?v=4" width="90;" alt="Sirherobrine23"/>
            <br />
            <sub><b>Sirherobrine23</b></sub>
        </a>
    </td>
    <td align="center">
        <a href="https://github.com/rabin-HE">
            <img src="https://avatars.githubusercontent.com/u/96038890?v=4" width="90;" alt="rabin-HE"/>
            <br />
            <sub><b>rabin-HE</b></sub>
        </a>
    </td>
    <td align="center">
        <a href="https://github.com/fortifying">
            <img src="https://avatars.githubusercontent.com/u/60229681?v=4" width="90;" alt="Heinz Der Flugel"/>
            <br />
            <sub><b>Heinz Der Flugel</b></sub>
        </a>
    </td>
  </tr>
  <tr>
    <td align="center">
        <a href="https://github.com/gustvtech">
            <img src="https://avatars.githubusercontent.com/u/111547125?v=4" width="90;" alt="Gustavo Rocha"/>
            <br />
            <sub><b>Gustavo Rocha</b></sub>
        </a>
    </td>
    <td align="center">
        <a href="https://github.com/linyu190215">
            <img src="https://avatars.githubusercontent.com/u/225532281?v=4" width="90;" alt="linyu190215"/>
            <br />
            <sub><b>linyu190215</b></sub>
        </a>
    </td>
    <td align="center">
        <a href="rodrigogs">
            <img src="https://avatars.githubusercontent.com/u/2362425?v=4" width="90;" alt="rodrigogs"/>
            <br />
            <sub><b>rodrigogs</b></sub>
        </a>
    </td>
  </tr>
</table>
<!-- readme: contributors -end -->

### License

XStreaming strictly complies with the [AGPL v3 license](./LICENSE). If other projects refer to or borrow from this project's implementation, please strictly comply with this license.
