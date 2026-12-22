# 弦修音 XianXiuYin（Vocal Pitch Editor）

版本 **v261222A**（版本号规则：发布日期 YYMMDD + 当日发布序号字母，A 表示当天第一版）

一个独立的 Windows 桌面软件：导入歌声音轨（干声），自动分析每个音符，在类似 Cubase / Auto-Tune 的钢琴卷帘里用鼠标调整音高、长度、颤音，最后导出修音后的音频。所有处理都在本地完成，不需要联网，也不需要安装任何插件或 DAW。

![主界面](docs/screenshot.png)

## 功能

| 模块 | 内容 |
|---|---|
| 音频导入 | WAV / MP3 / FLAC / AIFF / OGG，单声道或立体声，任意采样率（播放时自动重采样） |
| 音高分析 | WORLD 声码器（DIO+StoneMask 快速模式，Harvest 精细模式），共振峰保持不变 |
| 自动音符检测 | 根据音高曲线和音量检测音符（"字"），灵敏度、最短音符时长可调 |
| 钢琴卷帘 | 横向柱状音符 + 真实音高曲线 + 颤音波形；键盘标注 C D E F G A B；滚轮缩放、滚动、拖动键盘区滚动 |
| 鼠标编辑 | 上下拖动音符改音高；拖动左右边缘改起止时间；框选（Shift 加选、Ctrl 取消）；双击还原 |
| 试听 | 点击音符试听该音符；拖动过程中持续试听，松手后继续循环 1.2 秒；空格播放/停止；Esc 停止试听 |
| 吸附 | 吸附到半音，或吸附到大调 / 小调 / 五声调式（可选根音）；按住 Alt 自由微调（音分） |
| 批量操作 | 全选、框选后批量移调、删除、分割（S）、合并（M）、还原音高（R）、复制粘贴 |
| 颤音 / 漂移 | 每个音符有"颤音保留"（0~200%）和"音高漂移修正"（0~100%）两个滑杆，并支持全局"过渡时间" |
| 播放 | 实时合成播放，空格键播放/停止，点击标尺定位，可循环播放选中区域（或全曲） |
| 音频设置 | 工具栏"音频设置"：选择输出设备（WASAPI / DirectSound / ASIO 自动回退）、播放 1 秒测试音；状态栏显示当前音频设备 |
| 工程文件 | 保存 / 另存为 / 打开 `.vpe` 工程（音频内嵌在工程里，撤销历史不保存）；每 5 分钟自动保存；关闭窗口时提示保存 |
| 撤销 / 重做 | Ctrl+Z / Ctrl+Y，最多 100 步 |
| 导出 | WAV 24-bit、FLAC 24-bit、MP3 320 kbps |
| 界面 | 启动自动最大化、中文（统一使用系统中文字体，避免按钮乱码）、暗色专业主题；工具栏含"关于"页（版本、版权、出品与联系方式） |

## 快速开始（Windows）

1. 解压 `XianXiuYin_Windows_x64_v261222A.zip`。
2. 双击 `XianXiuYin.exe`（免安装，不需要运行库，64 位 Windows 10/11）。
3. 点击"打开干声"导入一段清唱的干声音轨（推荐 WAV，人声最好干净、无混响/伴奏）。
4. 分析完成后音符会显示在钢琴卷帘里，可直接点击/拖动试听和编辑。
5. 点击"保存"（Ctrl+S）把编辑结果存成 `.vpe` 工程，下次用"打开"继续编辑。
6. 点击"导出"，选择 WAV / FLAC / MP3。

`testdata/` 里有一个合成测试音频（C4、E4、G4、A4 四个带颤音的音符），可用来快速验证。

### 听不到声音时

v261220A 已修复"软件始终没有声音"的问题（根因：播放器没有绑定渲染器，播放输出一直为静音）。如果仍然听不到声音，状态栏会显示当前音频设备，点击工具栏"音频设置"可以查看输出电平表（播放时应跳动）、选择输出设备、播放测试音。诊断信息会写入临时目录的 `XianXiuYin_audio_log.txt`（Windows 为 `%TEMP%`）。软件会依次尝试 WASAPI、DirectSound、ASIO 三种后端；若设备能打开但系统没有回调（虚拟机/远程桌面等），播放头会自动改用定时器推进，编辑和导出不受影响。

## 操作说明

| 操作 | 鼠标 / 键盘 |
|---|---|
| 播放 / 停止 | 空格键，或"播放"按钮 |
| 试听音符 | 点击音符（播放一次）；拖动音符（拖动中循环试听，松手后继续 1.2 秒） |
| 定位播放头 | 点击时间标尺，或左右方向键（±1 秒），Home 键回开头 |
| 选中音符 | 左键点击；Shift+点击加选；Ctrl+点击取消/加选；空白处拖框选 |
| 移动音高 | 上下拖动音符（默认吸附半音/音阶）；按住 Alt 自由微调 |
| 修改长度 | 拖动音符左/右边缘 |
| 还原音高 | 双击音符，或"还原音高"按钮（R） |
| 分割 / 合并 | 光标处分割（S）、合并选中相邻音符（M），或右侧按钮 |
| 删除 | Delete / Backspace |
| 复制 / 粘贴 | Ctrl+C / Ctrl+V |
| 撤销 / 重做 | Ctrl+Z / Ctrl+Y |
| 保存 / 另存为 | Ctrl+S / Ctrl+Shift+S（工具栏"保存"“另存为”） |
| 打开 | Ctrl+O，可打开音频文件或 `.vpe` 工程（Windows 对话框文件类型过滤：WAV / AIF / FLAC / MP3 / OGG / VPE，输入 `*.*` 显示全部） |
| 缩放 | 滚轮；+ / - 键；F 键适应窗口 |
| 停止试听 | Esc |
| 右键音符 | 上下文菜单：还原音高、颤音 0% / 100% 等 |

## 参数说明

* **吸附半音 / 音阶**：勾选后拖动会吸附到半音；选择"大调 / 小调 / 五声"后按所选调式吸附（可设置"调"根音）。
* **检测精度**：快速（DIO+StoneMask，几秒内完成）或精细（Harvest，更准、更慢）。Harvest 是一整段计算、无法报告精确进度，进度条显示为流光动画。
* **重新检测**：重新运行分析并重新检测音符（会清除当前编辑）。
* **过渡时间**：音符起止处的滑音（portamento）时间，0 表示硬切换。
* **灵敏度**：越低越容易把轻声/气声段连成音符；越高越容易把噪点拆成短音符。
* **颤音保留**（每个音符）：0% 把颤音压平，100% 保留原始颤音，>100% 夸张。
* **音高漂移修正**（每个音符）：0% 不处理，100% 把音符内的慢速音高漂移拉回音符中心音高，只保留颤音。
* **按当前音阶吸附所选**：把选中音符一次性吸到当前调式。

## 工程文件（.vpe）与自动保存

"保存"会把当前工程写成 `.vpe` 文件：原始音频（float32 PCM）、全部音高分析数据、所有音符及其颤音/漂移参数、吸附与检测设置、视图（缩放、播放头、循环区间）都在一个文件里，换电脑打开也能原样继续编辑。格式为魔数 `XXYP` + 版本号 + zlib 压缩的数据块（JSON 元信息 + 音频 + 音高轨），末尾带 CRC32 校验，文件损坏或被截断时会拒绝打开并提示，不会覆盖当前工程。6 秒单声道干声约 0.6 MB。

* 标题栏文件名后的 `*` 表示有未保存的修改。
* 每 5 分钟自动保存一次（只有距上次修改超过 5 秒时才写盘）：已保存的工程写到同目录的 `<工程名>.autosave.vpe`；从未保存过的新工程写到临时目录 `%TEMP%\XianXiuYin_autosave\`。正式保存后会删除对应的自动保存文件。
* 再次打开工程（或重新加载同一音频）时，如果发现有比工程文件更新的自动保存，会询问"打开自动保存 / 打开已保存版本 / 忽略"。
* 撤销历史不写入工程文件（重新打开后撤销栈从空开始）。
* 关闭窗口时若有未保存的修改，会询问"保存 / 不保存 / 取消"："保存"存盘后退出，"不保存"直接退出（修改丢弃），"取消"（或 Esc）留在软件中。

## 导出

导出时会把每个音符的目标音高与原始音高曲线结合（保留颤音、处理滑音），使用 WORLD 合成（保留共振峰，避免"机器人声"），并在导出链路中加入峰值软限幅，防止削波。支持：

* **WAV**（24-bit PCM，推荐母带级编辑后续处理）
* **FLAC**（24-bit 无损压缩）
* **MP3**（320 kbps，由 libmp3lame 内置编码）

## 从源码构建

依赖：CMake ≥ 3.22，C++17 编译器；JUCE 7.0.x（首次配置时若 `./JUCE` 不存在会自动从 GitHub 下载 7.0.12，需要网络）；WORLD 声码器（已内置在 `vendor/world`）；libmp3lame（MinGW 的 Windows 构建已内置静态库；Linux 需要 `libmp3lame-dev`）。

### Linux

```bash
sudo apt install cmake ninja-build libfreetype-dev libfontconfig1-dev libx11-dev \
                 libxrandr-dev libxinerama-dev libxcursor-dev libgl1-mesa-dev \
                 libasound2-dev libjack-jackd2-dev libcurl4-openssl-dev libwebkit2gtk-4.0-dev \
                 libmp3lame-dev
./scripts/build_linux.sh
# 产物: build-linux/VocalPitchEditor_artefacts/Release/XianXiuYin
```

### Windows（Visual Studio 2022）

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
:: 产物: build\VocalPitchEditor_artefacts\Release\XianXiuYin.exe
```

如需 MP3 导出，请参考 `vendor/lame/README.md` 自行准备 libmp3lame（或使用 MinGW 构建脚本自带的库），不提供时程序会提示 MP3 不可用，WAV/FLAC 不受影响。

### 在 Linux 上交叉编译 Windows 版本（MinGW-w64）

```bash
sudo apt install cmake ninja-build g++-mingw-w64-x86-64-posix
./scripts/build_windows_mingw.sh
# 产物: build-win/VocalPitchEditor_artefacts/Release/XianXiuYin.exe（静态链接，无额外 DLL）
```

GitHub Actions 工作流 `.github/workflows/build.yml` 会在推送时自动构建 Windows（MSVC，runner 固定为 `windows-2022`）和 Linux 版本并上传产物。

### 发布新版本

修改 `CMakeLists.txt` 中的 `VPE_VERSION_STRING`（如 `v261218B`，同日第二版用 B），提交后打 tag `v261218B` 并创建 Release，上传 `XianXiuYin_Windows_x64_v261218B.zip`。

## 测试

```bash
# 核心测试：分析、检测、移调渲染（合成信号，检查移调准确性）
./build-linux/vpe_core_test

# 工程文件测试：保存/读取往返（音频 bit-exact）、篡改/截断/错误魔数拒绝、自动保存文件名
./build-linux/vpe_project_test

# 播放管线测试：后台分块渲染 + 播放器取块 + 重采样（44.1 kHz / 48 kHz）
./build-linux/vpe_player_test testdata/sample_notes_C4_E4_G4_A4.wav
VPE_DEVRATE=48000 ./build-linux/vpe_player_test testdata/sample_notes_C4_E4_G4_A4.wav

# GUI 端到端自测（无头环境需要 xvfb）：打开音频 → 检测 → 全选 +1 半音 → 撤销/重做 → .vpe 往返 → 保存/读取/自动保存 → 试听 → 导出
xvfb-run -a ./build-linux/VocalPitchEditor_artefacts/Release/XianXiuYin testdata/sample_notes_C4_E4_G4_A4.wav --selftest /tmp/out.wav
```

GUI 截图模式（用于文档）：`... testdata/xxx.wav --shot /tmp/shot.png`（4 秒后自动截图退出）。

## 实现概要

* **分析**：WORLD `DIO + StoneMask`（或 `Harvest`）得到每 5 ms 一帧的基频；按 RMS 做浊音/清音判定；对基频中值滤波后量化到 MIDI，合并连续段得到音符。
* **目标音高**：每个音符内，音高偏离音符中值的部分拆分为"慢速漂移"和"颤音"：慢速漂移可被衰减（drift 参数），颤音可缩放（vibrato 参数）；音符外保持原始音高；用过渡时间平滑目标 MIDI 曲线。
* **合成**：按需要分块调用 WORLD `CheapTrick + D4C + Synthesis`（保留原声的频谱包络和无周期性，即保留共振峰）；每块带上下文和交叉淡入淡出，避免块边界爆音。
* **实时播放**：后台渲染线程（`min(5, CPU 核数-1)`）按 0.75 s 一块渲染，音频线程在每个音频块开始时取块（只等当前块和交叉淡化需要的下一块）；下一块还没渲染好时播放头停在原处等待，不会跳过或静音；设备采样率与源采样率不一致时用 Lagrange 插值重采样；块指针用 `shared_ptr` 原子交换，不阻塞音频线程。
* **音频设备**：启动时 `AudioDeviceManager` 默认后端失败会自动逐个尝试其它后端（WASAPI → DirectSound → ASIO）；输出缓冲不小于 1024 采样（避免 CPU 较慢的机器爆音），设备支持时直接以文件采样率打开（省去重采样）；定时器检测回调计数，设备无回调时切到定时器播放；诊断日志（设备、采样率、缓冲、渲染器绑定、渲染块数、峰值、饥饿计数）每 2 秒写入 `XianXiuYin_audio_log.txt`。
* **试听**：点击/拖动音符时把播放循环限制在该音符区间（前后 40 ms 余量），拖动中随音符更新循环范围并优先渲染该区域，松手后继续循环 1.2 秒。
* **编辑模型**：`Project` 保存音符数组 + 撤销/重做栈（快照，100 步）；编辑时只重渲受影响的块；框选、拖拽、分割、合并、复制粘贴均基于快照。
* **导出**：独立线程按 4 s 一块渲染，交叉淡入淡出后软限幅写入 WAV/FLAC（JUCE）或 MP3（libmp3lame），界面显示进度并可取消。

## 已知限制

* 只处理音高和时长，不处理歌词、元音替换、齿音/气声比例等（如需可后续扩展）。
* 单音轨编辑；不支持实时监听和插件式 DAW 集成。
* 人声有混响、伴奏或明显噪声时检测质量会下降；建议导入干声。
* WORLD 合成会略微改变音色，不是 100% 原声质感；极端移调（超过 ±5 个半音）可能出现金属感。
* 内置 MP3 解码为 JUCE 的纯 C 解码器，极少数 MP3 文件可能无法导入（可先转成 WAV）。
* 采样率不是 44.1 kHz 时（如 48 kHz）且设备不支持该采样率时，播放会实时重采样，导出保持原采样率。
* 打开大型音频后的前 1~2 秒可能因 WORLD 渲染较慢而有短暂停顿，之后播放流畅。
* 开发环境的沙箱无法运行 Windows exe 和真实声卡，Windows 实机的声音输出仍需要实测（v261220A 在 Linux 虚拟声卡上已验证播放输出）；如听不到声音，请把 `%TEMP%\XianXiuYin_audio_log.txt` 发给作者。

## 第三方组件与许可

* **JUCE 7.0.12** — GPLv3 或商业许可（见 https://juce.com/juce-7-licence/ ）。本软件用于商业用途需购买 JUCE 商业许可，否则按 GPLv3 开源分发。
* **WORLD 声码器** — BSD-3-Clause（mmorise/World）。
* **libmp3lame (LAME 3.100)** — LGPL-2.0（MinGW 版本为静态链接，分发时需遵守 LGPL 条款；源码见 `vendor/lame` 说明）。
* 详细说明见 `LICENSES.md`。

## 联系方式

天琴工作室（Lyra Studio）出品，海舟（Lyrazhou）制作。
邮箱：fantasyland@163.com
