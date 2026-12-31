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

**For LSFG 4.0, update [Lossless Scaling](https://store.steampowered.com/app/993090/) on the default Steam branch.** You do not need a specific Steam build number. Use your own copy of Lossless Scaling. XStreaming ships without the DLL, model or extracted shaders.

| Android model | Steam branch | File to copy | Suggested preset |
| --- | --- | --- | --- |
| [LSFG 4.0](https://github.com/AreChen/LSFG4-VK) | Default (public) | `Lossless.dll` | Balanced |
| LSFG 3.1 | `lsfg-vk` | `lsfg-vk.dll` | Compatibility |

1. **On your PC**, right-click Lossless Scaling in the Steam Library. To change branches, open **Properties → Game Versions & Betas**, select the branch above and wait for the update to finish.
2. Right-click Lossless Scaling again and choose **Manage → Browse local files**. Copy the file in the table to **Downloads** on your Android device. Skip the similarly named `LosslessScaling.dll`. If you want both models, copy each file before switching branches.
3. **On Android**, use the native player. Open **Settings → Display → LSFG model files**, select the matching model and tap the import button. Choose the file in Downloads.
4. Return to **Display → LSFG preset**, choose the suggested preset, save and enable **Smart frame generation**. The app stores both imports separately.

If the file is rejected, see [DLL troubleshooting](docs/lsfg4-android.md#if-import-fails).

FP16 is requested by default. Optional edge protection can be expensive on 3.1. On older GPUs, compare Original and Tiled preprocessing with protection off.

Both suggested presets start at 2× with automatic input detection. For a known 30 FPS game, you can set input to 30 FPS after choosing the preset. Automatic multiplier selection can choose 1×, and overload can reduce the active multiplier.

Requires a compatible Vulkan 1.2+ device or Vulkan 1.1 with the required extensions. WFG 2× remains available without a DLL. See [requirements and testing](docs/lsfg4-android.md).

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
        <a href="https://github.com/AreChen">
            <img src="https://avatars.githubusercontent.com/u/20765464?v=4" width="90;" alt="AreChen"/>
            <br />
            <sub><b>AreChen</b></sub>
        </a>
    </td>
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
        <a href="https://github.com/rodrigogs">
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
    <td align="center">
        <a href="https://github.com/Felpsnm">
            <img src="https://avatars.githubusercontent.com/u/62040245?v=4" width="90;" alt="Felipe Nelli Martins"/>
            <br />
            <sub><b>Felipe Nelli Martins</b></sub>
        </a>
    </td>
  </tr>
</table>
<!-- readme: contributors -end -->

### License

XStreaming strictly complies with the [AGPL v3 license](./LICENSE). If other projects refer to or borrow from this project's implementation, please strictly comply with this license.
