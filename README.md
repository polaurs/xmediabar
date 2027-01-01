# XMediaBar

[项目主页](https://github.com/polaurs/xmediabar) · [致敬 Melos](#致敬-melos) · [MITNC-1.0 许可](#许可)

Windows 上的音乐胶囊。曲目和播放来自现有播放器，界面与交互由 XTS 编写，绘制和透明窗口由同级目录的 XFrame 提供。使用 Windows x64 开发版，尚未签名。

![带右侧封面的任务栏胶囊](docs/shots/taskbar.png)

| 下方居中 | 顶部灵动岛展开 | 悬浮球 |
| --- | --- | --- |
| ![下方居中](docs/shots/lower.png) | ![灵动岛](docs/shots/island.png) | ![悬浮球](docs/shots/orb.png) |

## 开始使用

从托盘退出旧版，将便携包解压到独立目录，双击 **XMediaBar.exe**。右击胶囊或托盘图标选择模式、进入设置或恢复鼠标交互。打开设置按 Ctrl + F 搜索。默认不联网查词、不登录启动。

使用 MSI 安装时，如果旧包报错 `2228`，请关闭错误窗口并退出托盘中的 XMediaBar，直接运行 **0.1.11-dev 或更新版本** 的 MSI。无需删除原有设置、缓存或程序文件。[修复与升级测试记录](docs/verification.md)

- **播放与歌词**　「歌词 → 显示与校准」分别列出播放器和歌词来源。网易云播放时也可以从 QQ 音乐匹配歌词。要换播放会话，在「媒体源」选择播放器或自动跟随。要换文字提供方，在「歌词 → 匹配来源」拖动标签。[查看双来源示例](docs/shots/player-and-lyrics.png)
- **网易云时长与单曲循环**　到「媒体源 → 选择来源」查看时长依据。播放器漏报时可使用同曲窗口、LRC 声明或已启用的匹配来源。单曲循环时，面板进度与歌词一起回到开头。参考时长不会开启跳转。[排查方法](docs/START.txt) · [时长来源示例](docs/shots/duration.png)
- **QQ 音乐**　打开播放器的系统媒体传输控件（SMTC），切换歌曲。到「媒体源 → QQ 音乐」确认连接，再选「仅为 QQ 音乐 SMTC 联网」。同时运行多个播放器时，可点「固定 QQ 音乐 SMTC」。[查看设置页](docs/shots/qq-music.png)
- **来源排序**　「歌词 → 匹配来源」里，单击标签启停，按住左右拖动改变顺序。按 Esc 或拖出标签栏取消。可选仅为 QQ 音乐 SMTC 联网、所有播放器或关闭。关闭时排序不会发请求。[拖动预览](docs/shots/lyric-drag.png)
- **优先同平台歌词**　默认关闭。经常在网易云和 QQ 音乐之间切换时，可启用两个来源标签，选择「所有播放器」，再打开此选项。当前平台排在已启用的在线来源首位，找不到再按标签顺序查询。标签位置不变，数字显示实际顺序。[查看网易云优先示例](docs/shots/prefer-player.png)
- **独占或多个版本**　到「歌词 → 更换歌词」查找版本，核对专辑、歌手、时长。也可以粘贴 QQ 音乐详情长链接或数字歌曲编号，只向 QQ 目录查询编号，点击候选后才应用。公开来源无可用文字时，选择本地 LRC 或明文 QRC。[查看匹配选项](docs/shots/lyric-sources.png)
- **位置**　「悬浮与面板」可切任务栏、顶部灵动岛、下方居中、自由悬浮和悬浮球。下方模式默认距离屏幕底部 16%。可保留任务栏副本。
- **校准**　「歌词 → 显示与校准 → 播放器校准」可给不同播放器设置时间偏移。单曲设置优先，点「跟随播放器」恢复默认值。[查看校准](docs/shots/calibration.png)
- **歌词联动**　「专注模式 → 歌词联动」可预览八种效果。默认关闭。启用后在本机按带时间轴的歌词触发，支持逐字、译文回退和三种强度。[查看预览](docs/shots/lyric-effects.png)
- **手势**　将胶囊拖回任务栏恢复停靠，长按约半秒后拖到屏幕顶部进入专注。可在「胶囊与卡片 → 手势」关闭。右击胶囊可主动打开 Shazam 识曲网页，应用不录音。
- **预览**　运行 `XMediaBar.exe --demo` 进入无声演示。`--island` 和 `--lower` 是对应的演示快捷方式。仅在正常模式保存偏好。
- **可选组件**　XMBLink.exe 只在你选择「启动与联动」中的播放器后用于等待指定的桌面应用。安装包不会自动开启它。选择「仅手动启动」可撤销。

[详细使用说明](docs/START.txt) · [与 Melos 的功能对照与缺口](docs/parity.md) · [测试范围与验收记录](docs/verification.md)

## 构建

保持 `xtsc`、`xframe`、`xmediabar` 为同级目录。使用 PowerShell 7.2+、x64 XTS 编译器和配套 LLVM-MinGW 工具链、MSVC 2022 桌面 C++ 组件、含 C++/WinRT 的 Windows SDK，以及 [xts.json](xts.json) 指定的 XFrame 0.2.0-dev。需包含 Windows 叠加窗口模块的 `borrowedHwnd` 和 `frameBgra` 接口。使用独立编译器路径时可传 `-Compiler` 和 `-Toolchain`。

xtsc v111.1 和 v112 使用 [xts.lock](xts.lock) 校验本地依赖，通过 `xframe/window`、`xframe/graphics`、`xframe/win/overlay` 导入，按需链接 Windows 绘图实现。锁文件只记录路径和版本，本版对应 [XFrame 0.2.0-dev](https://github.com/polaurs/XFrame/tree/09e71db6543fd655569283412326be2d7c675929)。v108 仍可用下面的构建脚本，它根据公开导出表生成相对导入副本到 `build/legacy-xts`，不会改动源码或安装全局工具。直接用原始模块做类型检查需要支持本地包的编译器。

```powershell
./build.ps1 build
./build.ps1 test
./build.ps1 integration
./build.ps1 stress
./build.ps1 package
```

本机同时有两代编译器时，可显式使用新版。

```powershell
$cc = (Resolve-Path ../xtsc/dist/xtsc-windows-x64-v112/stage2/xtsc.exe).Path
$legacy = (Resolve-Path ../xtsc/dist/xtsc-windows-x64-v108-r1/stage2/xtsc.exe).Path
& $cc deps src/main.xts
& $cc --check --json --locked src/main.xts | ConvertFrom-Json | Select-Object success,diagnostics
./build.ps1 test -Compiler $cc
./tests/compilers.ps1 -LegacyCompiler $legacy -PackageCompiler $cc
```

`test` 使用自写的文字、图像、模拟接口和临时文件。`integration` 需要可交互 Windows 桌面，会短暂发布自建静音媒体会话。打包输出在 `dist`，包含 ZIP、当前用户 MSI、摘要和本地更新清单。不会安装应用或替换正在运行的副本。

## 代码位置

- `src/*.xts`、`src/prefs`、`src/scenes` 负责布局、命中测试、动效、设置和场景。
- `src/native` 负责 Windows 会话、音频分析、歌词读写、桌面适配、托盘与偏好。单曲身份和请求代次用于丢弃过期结果。
- `src/link` 是可选的登录联动组件。
- `../xframe/src` 是可复用的图形接口和平台实现。图形、媒体逻辑、第三方服务都留在应用或独立库内。

## 致敬 Melos

感谢 [Yourkaikai](https://github.com/Yourkaikai) 和 [Melos](https://github.com/Yourkaikai/Melos) 的贡献者。把播放控制放进任务栏、把胶囊拖成桌面卡片、让歌词随音乐逐字点亮，这些交互都给了 XMediaBar 灵感。也可以在应用的[「关于与更新 → 关于」](docs/shots/about.png)中直接访问两个项目。

XMediaBar 由 [polaurs](https://github.com/polaurs) 使用 XTS、XFrame 和 Windows 原生接口独立实现，与 Melos 分别维护。我们参考了 [Melos V2.0.31](https://github.com/Yourkaikai/Melos/blob/4a56f5146e1e434de9b0c03f0e3335647d3ab764/README.md)，[功能对照](docs/parity.md) 记录了实现范围与差异。欢迎访问原项目，支持上游作者。

Melos 整体按 [GPL-3.0-or-later](https://github.com/Yourkaikai/Melos/blob/4a56f5146e1e434de9b0c03f0e3335647d3ab764/COPYING) 分发，随附代码的 MIT 声明与其他依赖见上游的[许可与致谢](https://github.com/Yourkaikai/Melos#许可与致谢)。本仓库的许可证不改变上游的授权。

## 许可

Copyright © 2027 polaurs。XMediaBar 自有代码与文档采用 [MIT + No Claude License 1.0](LICENSE)（`LicenseRef-MITNC-1.0`）。源码可见，使用与再分发受第 2 条限制。此许可与标准 MIT 有别，未获 OSI 开源认证。再分发时须保留版权、许可声明和第 2 条限制，完整条款以许可原文为准。

- ZIP 便携包和 MSI 安装目录中的 `LICENSE.txt` 覆盖本项目与 [XFrame 0.2.0-dev](https://github.com/polaurs/XFrame/blob/09e71db6543fd655569283412326be2d7c675929/LICENSE)，两份版权与许可声明相同。`XTSC.txt` 单独保留 [xtsc 运行库的版权与许可声明](docs/licenses/XTSC.txt)。
- 播放器、在线服务、音乐、歌词和封面的权利归各自权利人。示例图片来自程序的静音演示，发行包未附带商业音乐或歌词。

## 更多预览

![展开面板](docs/shots/panel.png) ![黑胶唱机](docs/shots/deck.png)

![专注模式](docs/shots/focus.png)
