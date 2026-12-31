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

**使用 LSFG 4.0 时，在 Steam 默认正式分支更新[小黄鸭（Lossless Scaling）](https://store.steampowered.com/app/993090/) 即可，无需查找构建号。** 请从自己购买的小黄鸭中复制文件。XStreaming 不附带 DLL、模型或提取后的着色器。

| 安卓插帧模型 | Steam 分支 | 要复制的文件 | 建议预设 |
| --- | --- | --- | --- |
| [LSFG 4.0](https://github.com/AreChen/LSFG4-VK) | 默认正式版（public） | `Lossless.dll` | 均衡 |
| LSFG 3.1 | `lsfg-vk` | `lsfg-vk.dll` | 兼容优先 |

1. **电脑上**，在 Steam 库中右键点击 Lossless Scaling。如需切换分支，打开「属性 → 游戏版本及测试版」，选择上表对应的分支，等待更新完成。
2. 再次右键点击 Lossless Scaling，选择「管理 → 浏览本地文件」。将上表中的文件复制到手机的「下载」目录。注意别选同目录的 `LosslessScaling.dll`。如果两个模型都要用，切换分支前先复制当前分支的文件。
3. **安卓端**使用原生渲染引擎，进入「设置 → 显示 → LSFG 模型文件」，选中对应模型，点击下方的导入按钮，从「下载」目录选择刚复制的文件。
4. 返回「显示 → LSFG 预设」，选择上表推荐的预设，保存后开启「智能插帧」。两个模型的文件会分别保存。

如果提示 4.0 文件不兼容，请先确认 Steam 已切回默认正式版，再从安装目录重新复制 `Lossless.dll`。旧版同名文件可能只含 3.x 模型。Windows 文件属性中的版本号也可能与插帧模型版本不同。

默认请求 FP16。边缘保护可选，3.1 上负载较高。测试老 GPU 时建议关闭保护，在相同条件下对比「预处理路径」中的原始和分块。

以上预设均默认使用 2× 并自动识别输入帧率。已知游戏为 30 FPS 时，可在选择预设后手动指定输入为 30 FPS。自动倍率可能选择 1×，负载过高也会降档。

需要兼容的 Vulkan 1.2 或更新设备，部分具备所需扩展的 Vulkan 1.1 设备也可使用。WFG 2× 无需 DLL。详见[硬件要求与测试方法](docs/lsfg4-android.md)。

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

### 开源协议

XStreaming 严格遵循 [AGPL v3 协议](./LICENSE)，如其他项目借鉴本项目实现，请严格遵循此协议。
