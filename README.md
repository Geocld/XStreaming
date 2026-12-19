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
For native streaming, import **one** file from your own Steam copy of Lossless Scaling under **Settings → Display → Import DLL**. Select LSFG and enable **Smart frame generation**. The next session uses the last file successfully imported.

| Steam branch | File | Android renderer |
| --- | --- | --- |
| `lsfg-vk` (build `24979361`) | `lsfg-vk.dll` | Vulkan 1.1 or later with Android hardware buffer support, extended storage image formats, 32×32 workgroups and sufficient descriptor limits. Tested on Adreno 840. |
| Default | `Lossless.dll` | Original [LSFG-Android](https://github.com/FrankBarretta/LSFG-Android) path |

For the Vulkan file, switch to [the lsfg-vk branch](https://lsfg-vk.dev/docs/installation/) in the Steam properties for Lossless Scaling and copy the file from the installation directory. Keep the original filename. Only the tested layout is accepted (SHA-256 `d22b2d3f77b31fb7926a08dec2a118c6e83ba6e772fe0f16476abf986c865804`). If the GPU cannot initialize the Vulkan path, streaming continues without LSFG. Import the default branch file to switch back. XStreaming does not bundle either DLL or extracted shaders.

For `lsfg-vk.dll`, the GPU must support 111 sampled images and 111 storage images per set and compute stage, and 226 resources per stage. FP16 needs `shaderFloat16` and, on Vulkan 1.1, `VK_KHR_shader_float16_int8`. Without FP16 support the app uses FP32. If a required feature or limit is missing, the stream shows the initialization error.

Frame generation is off by default. On first use, LSFG detects the input frame rate automatically and defaults to 2×. For example, 30 FPS input targets 60 FPS. Display refresh rate, thermal limits and device load can affect the actual frame rate. WFG does not require a DLL.

With `lsfg-vk.dll`, the native player uses FrameFlow VK. In the stream quick menu, turn on **FrameFlow · Edge guard** to try local reverse prediction near motion boundaries. It starts off and uses extra GPU time. WFG also respects automatic and manual input FPS. See [Android setup and comparison](docs/frameflow-android.md).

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
    <td align="center">
        <a href="https://github.com/shj4588">
            <img src="https://avatars.githubusercontent.com/u/194918703?v=4" width="90;" alt="shj4588"/>
            <br />
            <sub><b>shj4588</b></sub>
        </a>
    </td>
  </tr>
</table>
<!-- readme: contributors -end -->

### License

XStreaming strictly complies with the [AGPL v3 license](./LICENSE). If other projects refer to or borrow from this project's implementation, please strictly comply with this license.
