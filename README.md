# XMediaBar

[下载 Windows 版](https://github.com/polaurs/xmediabar/releases) · [项目主页](https://github.com/polaurs/xmediabar) · [致敬 Melos](#致敬-melos) · [MITNC-1.0 许可](#许可)

Windows 上的音乐胶囊。曲目和播放来自现有播放器，界面与交互由 XTS 编写，绘制和透明窗口由同级目录的 XFrame 提供。Windows x64 Beta 版从 0.1.17 起支持应用内更新签名。安装包尚无 Windows 代码签名证书，系统仍可能提示未知发布者。

![带右侧封面的任务栏胶囊](docs/shots/taskbar.png)

| 下方居中 | 顶部灵动岛展开 | 悬浮球 |
| --- | --- | --- |
| ![下方居中](docs/shots/lower.png) | ![灵动岛](docs/shots/island.png) | ![悬浮球](docs/shots/orb.png) |

## 开始使用

从[发行页面](https://github.com/polaurs/xmediabar/releases)选择 Windows x64 安装版或便携版。升级前先从托盘退出旧版，保留设置和歌词缓存。

- **安装版 MSI**　运行安装包并确认安装。看到安装成功提示后点击 Finish，打开开始菜单，搜索并启动 **XMediaBar**。安装程序不会自动打开音乐胶囊。也可以按 Win + R，输入 `%LOCALAPPDATA%\Programs\XMediaBar\XMediaBar.exe` 启动。
- **便携版 ZIP**　完整解压到新目录，再双击 **XMediaBar.exe**。

右击胶囊或托盘图标可选择模式、进入设置或恢复鼠标交互。打开设置按 Ctrl + F 搜索。默认不联网查词、不随登录启动。

**从 0.1.16-beta 及更早版本升级**需要手动安装一次，才能用上内置的更新公钥。0.1.13-beta 起可在应用内下载，点「查看文件」定位 MSI，再退出旧版并运行安装包。更早的版本可直接从发布页下载。

**后续更新**　在[「关于与更新 → 检查更新」](docs/shots/updates.png)点「立即检查」。Beta 版会提示新的 Beta 和正式版。每日自动检查默认关闭，开启后也只检查版本和签名。你选择下载 MSI、校验通过后，才会出现「退出并升级」。确认框默认选「否」。点「是」后应用保存设置、复验安装包，成功打开安装向导后退出。取消会继续运行。便携版 ZIP 始终需要手动解压。

使用 MSI 安装时，如果旧包报错 `2228`，请关闭错误窗口并退出托盘中的 XMediaBar，直接运行 **0.1.11-dev 或更新版本** 的 MSI。无需删除原有设置、缓存或程序文件。[修复与升级测试记录](docs/verification.md)

- **播放与歌词**　「歌词 → 显示与校准」分别列出播放器和歌词来源。网易云播放时也可以从 QQ 音乐匹配歌词。要换播放会话，在「媒体源」选择播放器或自动跟随。要换文字提供方，在「歌词 → 匹配来源」拖动标签。[查看双来源示例](docs/shots/player-and-lyrics.png)
- **网易云时长与单曲循环**　「媒体源 → 同步详情」分别显示 Windows 上报的时间和胶囊采用的进度。缺少时长时，默认在本机核对网易云播放列表与私人 FM，可在「连接选项」关闭。单曲循环可借助音频会话状态纠偏。若中途接入后起点仍不准，可点「校准本地进度」或展开歌词后「按这句对齐」，不会跳转播放器。[同步详情](docs/shots/sync-source.png) · [排查方法](docs/START.txt) · [对齐示例](docs/shots/local-clock.png)
- **胶囊外观**　右击胶囊打开[快捷面板](docs/shots/glass-menu.png)。在「胶囊与卡片」里可预览[四种材质和逐句自适应宽度](docs/shots/materials.png)，调整[细线频谱与玻璃边光](docs/shots/lighting.png)。
- **异常诊断**　在「关于与更新 → 异常诊断」手动开启，默认关闭。遇到错位时可右键胶囊选择「标记歌词错位」。报告只在本机保存，最多 60 MB。可先预览再导出，是否附到公开的 GitHub Issue 由你决定。[查看设置](docs/shots/diagnostics.png) · [记录内容与触发条件](docs/diagnostics.md)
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

使用 Windows x64、PowerShell 7.2+、**xtsc Windows v120 或更新版本**和配套 LLVM-MinGW 工具链、MSVC 2022 桌面 C++ 组件以及含 C++/WinRT 的 Windows SDK。将 `xframe` 与 `xmediabar` 放在同一父目录下。构建默认使用 PATH 上的 `xtsc`，也可以指定 `-Compiler` 和 `-Toolchain`。

[xts.json](xts.json) 和 [xts.lock](xts.lock) 锁定同级的 [XFrame 0.2.2-dev](https://github.com/polaurs/XFrame/tree/v0.2.2-dev)。更新源码时请同时更新框架。构建会先从 [host.xts](src/host.xts) 生成 `build/host.imports.h`，检查依赖锁和只读指针声明。C++ 宿主编译时会核对签名。导入头内容变化会使 `bridge.cpp` 重新编译。安装版和便携版均无需单独安装编译器或框架。

```powershell
./build.ps1 build
./build.ps1 test
./build.ps1 integration
./build.ps1 stress
```

日常构建默认使用 `--release --incremental --cache-dir build/xts-cache`。Windows xtsc v116.1 起也会缓存 XFrame 的原生 C 对象，每次仍按当前输入链接。打包使用整程序构建。用 `./build.ps1 build -Verbose` 查看模块命中数和复用的文件。

辅助程序、宿主对象、DLL、图标、资源与 GUI 副本按输入和产物的内容摘要复用。首次切换到新版脚本会重建原生对象。用 `./build.ps1 build -Rebuild` 强制重建并禁用本次 XTS 缓存。更换同版本 SDK 的系统头文件或库后也请执行一次强制重建。

同级目录有完整的 v120 自举包时，可对照 stage2 整程序和 stage3 分模块构建。使用同一编译器时，直接运行 `./tests/compilers.ps1` 即可。

```powershell
$bundle = (Resolve-Path ../xtsc/dist/xtsc-windows-x64-v120).Path
$cc = "$bundle/stage2/xtsc.exe"
& $cc lock --check
& $cc --check --json --locked src/main.xts | ConvertFrom-Json | Select-Object success,diagnostics
./tests/compilers.ps1 -Compiler $cc -SplitCompiler "$bundle/stage3/xtsc.exe"
```

[对照测试](tests/compilers.ps1)会用 `./build.ps1 measure` 生成独立的 `build/XMediaBar.Metrics.exe`。两种构建都运行隐藏交互和全量渲染，检查 XTS 堆分配并逐张对比 PNG。可用 `./build.ps1 build -WholeProgram` 单独构建整程序版本。

`test` 使用自写的文字、图像、模拟接口和临时密钥。普通构建和测试无需发布权限。`integration` 需要可交互 Windows 桌面，会短暂发布自建静音媒体会话。

### 更新源与校验

默认构建使用 `-UpdateBase github`，匿名读取 [polaurs/xmediabar 的发布记录](https://github.com/polaurs/xmediabar/releases)。预发布版从最近 30 条发布中按版本号选取同渠道或更稳定的版本。正式版只查询 GitHub 标记的最新正式版。公开标签格式为 `v主版本.次版本.补丁版本`，可附加 `-dev` 或 `-beta`，有后缀的版本需标记为预发布。相同数字下的顺序为开发版、Beta、正式版。

程序先用[内置公钥](resources/update-p256.pub)验证 `XMediaBar-win-x64.json.sig` 对 JSON 原始字节的签名，再核对 GitHub 附件信息，按文件 ID 下载你选择的包。文件名、大小和 SHA-256 必须与签名清单一致。MSI 还需匹配产品名、升级码和版本。若当前程序带有 Windows 代码签名，MSI 还需通过相同受信任证书的检查。检查和下载都不附带用户账号、曲目或诊断数据。

**离线核验**　将同一版的 JSON、`.json.sig` 和 MSI 或 ZIP 放入同一目录，在应用里点「选择本地清单」并选择 JSON。优先核对 MSI。若要同时验证两个包，可从可信源码目录执行以下命令，按需替换路径和版本。

```powershell
./tools/Verify-Release.ps1 -Directory ./dist/releases/v0.1.17-beta -Version 0.1.17-beta
```

**维护者打包**　在持有发布密钥的 Windows 账户下执行 `./build.ps1 package -Rebuild`。上传 `dist` 里的 MSI、ZIP、`XMediaBar-win-x64.json`、`XMediaBar-win-x64.json.sig` 和 `SHA256SUMS.txt`。保留 JSON 原始字节，签名之后请勿再修改包或换行符。打包只验证文件和升级条件，不会执行安装。[签名格式与密钥保管](docs/update-signing.md)

构建时可用 `-UpdateBase ''` 仅保留本地文件校验，或用 `-UpdateBase 'https://downloads.example.org/xmediabar'` 指定直接提供清单和包的 HTTPS 目录。常规测试使用内存里的模拟发布信息。单独运行 [GitHub 联网测试](tests/github_live.ps1) 才会访问真实发布，下载测试不会执行下载的文件。

```powershell
./tests/github_live.ps1 -Run
./tests/github_live.ps1 -Run -RunningVersion 0.1.16-beta -Download
```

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

- ZIP 便携包和 MSI 安装目录中的 `LICENSE.txt` 覆盖本项目与 [XFrame 0.2.2-dev](https://github.com/polaurs/XFrame/blob/v0.2.2-dev/LICENSE)，两份版权与许可声明相同。`XTSC.txt` 单独保留 [xtsc 运行库的版权与许可声明](docs/licenses/XTSC.txt)。
- 播放器、在线服务、音乐、歌词和封面的权利归各自权利人。示例图片来自程序的静音演示，发行包未附带商业音乐或歌词。

## 更多预览

![展开面板](docs/shots/panel.png) ![黑胶唱机](docs/shots/deck.png)

![专注模式](docs/shots/focus.png)
