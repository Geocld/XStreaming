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

## 衍生分支说明

> **本仓库是从上游 [XStreaming](https://github.com/Geocld/XStreaming) 衍生的个人修改分支，不是官方版本。** 已同步上游 `main`（截至 `f85fd08`）；下列增强与原作者无关，问题请反馈给本分支维护者。

原版帧生成按 60fps 输入流设计。但串流 30fps 的游戏时，服务端会把每帧复制成两帧凑够 60fps 推流（`A A B B`）。LSFG 分不清重复帧和真实帧，把重复帧也拿去插值——插出的中间帧无效，还挤占 pacing 队列，实测**比不开插帧更卡**。

上游最新版本已提供基础 **30 FPS 插帧输入模式**，在帧进入 LSFG 之前把重复帧挡掉，让 30fps 游戏真正拿到 30→60 的插帧收益。本分支同步该实现，并额外保留串流快捷开关、方向全局统一、竖屏显示修复和共存构建：

- **隔帧丢弃**：`RTCFrameGenVideoView` 的 ImageReader 回调每隔一帧丢一帧，只把干净的 30fps 真实帧喂给 LSFG。
- **时间戳同步**：`videoFps=30` 让时间戳按 33.33ms 步进，C++ 侧 pacing 同步按 30fps 输入计算。
- **关闭防伪影**：防伪影阈值是按 60fps 重复帧流（相邻帧几乎无差异）调的；隔帧后的真实帧运动幅度会误触阈值，导致生成帧全部被抑制（性能面板显示 `60+0`）。30fps 模式下自动关闭该检测。
- **手动开关**：默认 60 FPS 完全保持原版行为；只在 `设置 → 显示 → 插帧输入帧率` 切到 **30 FPS** 时启用。

### 串流内快捷开关

串流中长按 Menu 键（或点悬浮菜单按钮）打开快捷设置，可**实时切换、无需重连**：

- 🎞️ **插帧输入帧率**：60 / 30 FPS 一键切换，与设置页共用同一配置。
- 性能面板开关现在会写回设置，下次进游戏自动保持显示状态。
- 原生竖屏模式下按返回键（或点加载 Spinner）现在也会呼出快捷设置；要退出请在菜单里选「Disconnect」。

### 原生竖屏模式修复

- **全屏显示**：竖屏不再显示 Android 状态栏（原来会遮挡顶部参数显示），横竖屏一致沉浸式全屏。
- **竖屏显示性能面板**：竖屏此前完全屏蔽了性能面板；现在开了面板会在画面顶部留一条黑色区域显示参数，不遮挡游戏画面，参数过长时自动换行并保持居中。

### 方向跟随系统「自动旋转」开关

**没有应用内开关**：串流时横屏 / 原生竖屏各自锁定轴向，是否允许画面随设备翻转 180 度完全由系统设置里的「自动旋转」决定——打开时按加速度计在同一轴向的正 / 反方向间切换，关闭时停在当前方向不再转。

方向状态在原生侧**全局统一**（进程级状态），所有页面、快捷设置、弹窗和串流会话共用同一份状态：关掉系统自动旋转后锁定的方向（包括倒转 180 度）会一直保持，**退出串流、重新进入串流、弹出提示、页面重新获焦都不会再弹回默认正向**；重新打开系统开关才恢复跟随。主界面在开关开启时交还系统（`SCREEN_ORIENTATION_USER`），关闭时同样保持已锁定的方向。

修复了「关了系统自动旋转还是会转」：原版与 orientation-locker 用的 `SCREEN_ORIENTATION_SENSOR*` 会**忽略**系统自动旋转设置，串流页的 JS 设备方向监听也会无视该设置反复硬锁。现在改为读取 `Settings.System.ACCELEROMETER_ROTATION`：开启时用传感器锁定，关闭时冻结当前方向（`SCREEN_ORIENTATION_LOCKED`，不会回弹成默认正向），并通过 `ContentObserver` 监听系统开关变化实时生效；`MainActivity` 在 `onResume` / 窗口焦点变化时重新断言锁定，防止系统弹窗把方向改回去。JS 侧只发「进入串流 / 离开串流」两个语义事件，不再各自重置方向。横屏、原生竖屏、Nano 串流和虚拟手柄编辑页统一走这套逻辑。

### 共存构建

新增 `fps30` product flavor，使用独立包名 `com.xstreaming.fps30`，可与官方版同时安装，图标右下角带黄色「30」角标便于区分。

```bash
cd android
./gradlew assembleFps30Release -PreactNativeArchitectures=arm64-v8a -PcargoBin=/path/to/cargo.exe
```

### 验证方法

开启性能参数显示后，帧率从原版的 `60+60`（真实帧+生成帧）变为约 **`30+30`**（总计 60fps）即为生效。

方向验证：先开启系统自动旋转，进串流后把设备倒转 180°，确认画面随之反转；再关闭系统自动旋转，画面应停在当前方向。退出串流、重新进入或弹出提示后方向不应改变；重新打开系统自动旋转后应恢复跟随。

> 注意：此模式假设游戏原生 30fps、服务端复制成 60fps。若游戏本身真是 60fps，误选 30 会丢掉真实帧。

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
`XStreaming`帧生成基于[LSFG-Android](https://github.com/FrankBarretta/LSFG-Android)，需要使用正版`Lossless.dll`导入后方可使用完整的帧生成功能，本项目不会提供`Lossless.dll`文件，请支持正版LSFG并获取正版`Lossless.dll`。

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
  </tr>
</table>
<!-- readme: contributors -end -->

### 开源协议

XStreaming 严格遵循 [AGPL v3 协议](./LICENSE)，如其他项目借鉴本项目实现，请严格遵循此协议。
