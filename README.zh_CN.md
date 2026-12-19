<p align="center">
  <a href="https://github.com/Geocld/XStreaming">
    <img src="https://raw.githubusercontent.com/Geocld/XStreaming/main/images/logo.png" width="258">
  </a>
</p>

<p align="center">
  开源Xbox/云游戏串流应用，支持Android/iOS.
</p>

## 介绍

XStreaming是一款开源的Xbox/云游戏串流移动端客户端，借鉴了[Greenlight](https://github.com/unknownskl/greenlight)提供的API接口和相关实现。

> 声明: XStreaming与Microsoft、Xbox没有关联。所有权和商标属于其各自所有者。

## iOS

`XStreaming`已经上架Apple store！因为上架限制商店命名`PeaSyo`。如果你喜欢这个应用，不妨花一杯咖啡的钱在商店买入来支持我们：

<a href="https://apps.apple.com/cn/app/peasyo/id6743263824">
    <img alt="Download on the App Store" src="https://raw.githubusercontent.com/Geocld/XStreaming/main/images/apple-store-badge.svg" style="height: 64px">
</a>

> XStreaming代码是完全开源的，你可以直接从源码构建自己的iOS版本，只需在`ios`分支获取代码即可编译。

## 鸿蒙
`XStreaming` 已上架华为App Gallery，支持HarmonyOS 5及以上系统，你现在就可以免费下载!

<a href="https://appgallery.huawei.com/app/detail?id=com.lijiahao.xstreamingoh" target="_blank">
    <img alt="Explore on App Gallery" src="https://raw.githubusercontent.com/Geocld/XStreaming/main/images/Huawei_AppGallery.png" style="height: 64px">
</a>

## Windows/MacOS/Linux(steamOS)

如果你在找 Windows/MacOS/Linux(steamOS) 平台的xbox串流应用, 请使用 [XStreaming-desktop](https://github.com/Geocld/XStreaming-desktop) 或 [Greenlight](https://github.com/unknownskl/greenlight).

## 大气层Switch
推荐使用优秀开源项目[LunarNX](https://github.com/thinkzhou/LunarNX)，原生大气层运行，支持主机串流和xCloud，最高支持1080P HQ，目前作者正在积极迭代，欢迎关注参与开发.

## 功能

- 串流Xbox One、Xbox Series S/X的音视频
- 支持1080P/1080P(HQ)
- AMD FidelityFX super resolution v1 [FSR 1]
- 基于lsfg的帧生成，骁龙设备实现30fps -> 60fps, 60fps -> 120fps的体验
- 支持外接、蓝牙、虚拟手柄，支持手柄振动
- 支持Webview/Native双渲染模式切换
- 支持手柄按键映射
- 支持Android TV
- 免代理云游戏
- 成就系统
- IPv6优先连接支持

<img src="https://raw.githubusercontent.com/Geocld/XStreaming/main/images/game.png" width="400" />
<img src="https://github.com/Geocld/XStreaming/blob/main/images/home.png" width="400" /> <img src="https://raw.githubusercontent.com/Geocld/XStreaming/main/images/xcloud.png" width="400" /><img src="https://raw.githubusercontent.com/Geocld/XStreaming/main/images/settings1.png" width="400" />


## 兼容性
XStreaming v2新增了双渲染内核机制，已兼容webview低于91的设备，如果串流界面出现白屏或无响应的情况，请在`设置 - 渲染引擎 - 选择Native`，即可用安卓原生渲染引擎播放视频流。

## 关于帧生成
在原生串流模式下，从自己购买的 Steam 版 Lossless Scaling 中选择**一份**文件，进入「设置 → 显示 → 导入 DLL」，选择 LSFG 并开启智能插帧。下次串流使用最后一次成功导入的文件。

| Steam 分支 | 文件名 | Android 插帧方式 |
| --- | --- | --- |
| `lsfg-vk`（构建 `24979361`） | `lsfg-vk.dll` | 需要 Vulkan 1.1 或更高版本、Android 硬件缓冲区、扩展存储图像格式、32×32 计算工作组和足够的描述符配额。已在 Adreno 840 验证。 |
| 默认分支 | `Lossless.dll` | 原有 [LSFG-Android](https://github.com/FrankBarretta/LSFG-Android) 路径 |

获取新版文件时，在 Steam 的 Lossless Scaling 属性中切换到 [lsfg-vk 分支](https://lsfg-vk.dev/docs/installation/)，从安装目录复制文件并保留原名。当前只接受已验证版本，SHA-256 为 `d22b2d3f77b31fb7926a08dec2a118c6e83ba6e772fe0f16476abf986c865804`。设备无法初始化新版时，串流会继续播放原画面。需要切回原版时导入默认分支的文件即可。应用不附带 DLL 或提取出的着色器。

`lsfg-vk.dll` 要求每个描述符集和每个计算阶段均能使用 111 个采样图像和 111 个存储图像，每阶段至少支持 226 个资源。FP16 需要 `shaderFloat16`，在 Vulkan 1.1 上还需 `VK_KHR_shader_float16_int8`。不支持 FP16 时自动使用 FP32。缺少必要特性或配额不足时，串流界面会显示初始化失败原因。

智能插帧默认关闭。首次开启后默认使用 2×，输入帧率自动识别。例如，识别到 30 FPS 时目标为 60 FPS。实际显示帧率受设备刷新率、温控和负载影响。WFG 无需导入 DLL。

导入 `lsfg-vk.dll` 后，原生串流使用 FrameFlow VK。在串流快捷菜单打开 **FrameFlow · 边缘保护**，可在运动边界附近尝试局部反向预测。该功能默认关闭，开启后会增加 GPU 开销。WFG 也支持自动识别和手动指定输入帧率。详见 [Android 设置与对比方法](docs/frameflow-android.md)。

## 本地开发

### 环境要求
- [React Native](https://reactnative.dev/) = 0.72.14
- [NodeJs](https://nodejs.org/) >= 20
- [Yarn](https://yarnpkg.com/) >= 1.22

### 运行项目

克隆本项目到本地:

```
git clone https://github.com/Geocld/XStreaming
cd XStreaming
```
安装依赖:

```
yarn
```

启动开发模式:

```
npm run android
```

## 开发文档

1. [登录认证，获得串流凭据](./docs/1.Auth_zh.md)
2. [Web API](./docs/2.Web_zh.md)
3. [串流](./docs/3.Stream_zh.md)

## 开发者

XStreaming 的发展离不开这些 Hacker 们，他们贡献了大量能力，也欢迎关注他们 ❤️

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

### 开源协议

XStreaming 严格遵循 [AGPL v3 协议](./LICENSE)，如其他项目借鉴本项目实现，请严格遵循此协议。
