# Changelog

## Nostalgia-OM v0.9.0

**从 v0.8.0 升级**，OM-3 可以直接向 iPhone 隔空投送照片。物理胶卷增加高清拍后预览，每卷可以记住自己的白平衡，电子快门支持自定义音效。原来的 LookLab 工作台更名为 **Spectra**。E-P1 仍为独立的 Alpha 版本。

### 升级前先看

- **OM-3** 在 Spectra 中使用内置补丁和原厂 1.1 底版，可自动下载底版。先备份 SD 卡及个人配方，在电脑上保留 `restore/` 中的原厂恢复文件。
- **机身和卡上模块要一起更新。** 将 `DCOLYMP/E1479999.BIN` 写入卡中，合并 `OM3MOD/`，配套更新 `GUIDES.BIN`、`LABELS.BIN`、`TONES.BIN`、`A53BENCH.DAT`、`S2SHIFT.DAT` 和新增的 `AIRDROP.DAT`。升级后请保留卡上的模块。旧版安装器可能漏装 AirDrop。
- **保留个人胶卷**。安装器检测到已有配方时会保留原有胶卷库。想使用新版标准卷组，请先导出自己的配方，再单独写入新卷组。不要用整个默认目录覆盖个人文件。
- **E-P1** 在 Spectra 中选择原厂 1.4 或 BODY 2.6 底版，输出 `DCOLYMP/E0689999.BIN`。两款机身的升级文件不能混用。

### OM-3 · AirDrop 隔空投送

- 在设置的 **Wi-Fi 按钮** 中选择 AirDrop 或原版 Wi-Fi。选择只会保存设置。回到拍摄画面，点 Wi-Fi 图标才会打开图库。标准配色和经典黑红界面均支持。
- 图库按时间从新到旧显示最多 72 张 JPEG，每页 4×3。按 **OK** 勾选一张或多张，按 **INFO** 选择接收设备，在 iPhone 上接受。接收端需开启 Wi-Fi、蓝牙并允许隔空投送。发送原尺寸 JPEG，暂不传输 ORF 或视频。
- 可以保持家庭 Wi-Fi 连接。相机会根据手机实际分配的时隙合并连续发送窗口，在较长空档预读下一张照片，并利用 TCP 选择性确认（SACK）定位需要补发的数据。
- 持续低速时显示提速建议，速度恢复后自动隐藏。仅有 1 个可用时隙时，持续 3 秒后提示。有 2–4 个时隙时，需持续 5 秒且当前和区间速度均低于 150 KB/s 才提示。可先暂停占网应用，或在控制中心断开当前网络，保持 Wi-Fi 和蓝牙开启。
- 每次启动无线会话时生成临时客户端证书。完成页显示传输结果，诊断数据自动写入 `OM3MOD/ADDIAG.TXT`。排查问题时请按 **MENU** 返回拍摄画面后再关机，保留日志即可，无需拍屏。

### OM-3 · 胶卷、显影与白平衡

- **拍后预览更清晰。** 负片浮现阶段沿用 320×240 动画，光带扫过时逐步显示高清成片。后屏以 800×600 居中显示完整的 4∶3 画面，电子取景器以 1024×768 显示。旧版暗房引擎仍使用小图预览。
- **物理卷提前准备。** 进入拍摄取景后，如果上次启用的物理卷与卡上记录匹配，相机会在后台提前唤醒显影引擎。首次半按快门时仍会核对当前胶卷。
- **每卷记住白平衡。** 浏览胶卷时保持当前白平衡，按 OK 或半按快门确认选卷后才载入该卷的设置。修改静态照片白平衡模式或自定义色温后，换卷再换回来会恢复之前的选择。关闭胶卷时恢复本次启用胶卷前的机身白平衡。
- **白平衡微调独立保存。** 每卷的 A–B 和 G–M 偏移可分别在 −7 至 +7 之间设置，拍摄时只应用一次。关闭胶卷补偿后使用机身偏移。机身各白平衡模式的微调和视频白平衡独立保留。
- **更新默认 20 卷。** 第 12–17 卷依次为 Sunlit Foliage、Roland Violet、Pro 400H、Pro 160S、Fuji C200 和 Vision3 500T。Reala Ace、NHG II 800 和 Superia 400 退出默认卷组。新卷组含 18 个物理卷，第 12、13 卷使用机身配方。
- **初始色温可编辑。** Portra 400 默认 5200 K，Gold 200 为 5500 K，Pro 400H 为 5600 K，Vision3 500T 和 CineStill 800T 为 3200 K。旧配方未记录白平衡模式时使用自动白平衡。
- 沿用 v0.8.0 的日期后背操作。在胶卷盒选中带彩虹条的物理卷，短按 **INFO** 切换日期后背，按 **OK** 确认。长按 **OK** 仍用于开关胶卷滤镜。

### OM-3 · 快门音与取景操作

- 新增 **电子快门音** 和 **快门音量**。在拍摄菜单 1 的「驱动模式」中可关闭声音，或选择音效 1–3，音量分 6 档。默认关闭音效，初始音量为第 4 档。相机在空闲时预加载选中的音效。
- 在 Spectra 打开 **快门音效**，选择内置预设或导入音频，试听后将生成的 `SHUTTER1.WAV`、`SHUTTER2.WAV` 或 `SHUTTER3.WAV` 放入 `OM3MOD/` 对应槽位。
- **显示风格由三种精简为两种**，保留标准配色和经典黑红，移除拟物胶片。调整经典黑红取景布局、对焦框及后屏与取景器的显示切换。支持触摸右下角 OK 区域打开 3×6 超级控制面板，轻触顶部黑条关闭。

### OM-3 · 修复与行为变化

- **回放胶卷标识**。单张回放时优先读取照片自身记录的胶卷编号，避免更换胶卷后旧照片跟着显示当前卷号。
- **裁切与放大对焦**。修正 5∶4、XPan、21∶9 下放大对焦和手动对焦辅助的取景区域，校正画幅菜单的输出尺寸。调整模式拨盘切换后的画幅恢复，避免旧比例覆盖自定义模式的设置。
- **颗粒与连拍**。修复启用胶片颗粒后，低 ISO 处理选择驱动优先时连拍可能关机的问题。受影响的拍摄改用细节优先处理。
- **ART 包围曝光兼容性**。为避免胶片颗粒与包围曝光组合导致重启，ART BKT 列表移除 COLOR 1–4。拍摄时会清除旧的 COLOR 勾选，其他已选艺术滤镜保留。
- **曲线导入**。如果新 `CURVES.BIN` 与当前胶卷全部不匹配，保留机身已有曲线，避免被无关卷组覆盖。

### Spectra · 网页与桌面工作台

- v0.8.0 的 LookLab 统一更名为 **Spectra**。更新暗房工作区、图库、胶卷编辑和写卡入口。Windows x64 和 macOS 通用版均免安装，内置 OM-3 和 E-P1 补丁，取消两个独立工具包。
- 新增 **数据目录**，可管理配方、图库索引、缩略图缓存和备份。桌面端首次启动且新库为空时，复制旧版数据与存储配置，保留原目录。网页版可在支持的浏览器中绑定本地文件夹，同一网站下继续识别已有图库和目录授权，浏览器可能要求重新授权。
- 物理胶卷编辑器可设置机身初始白平衡。新增电子快门音效编辑器，支持导入音频、波形预览、试听和 WAV 导出。
- OM-3 安装流程统一校验机身包和六个配套系统文件，支持更新已有卡并保留个人配方。桌面版可直接写卡，网页版请使用导出功能。
- 提供独立的离线参考图生成工具，其他相机项目可复用 Spectra 的物理胶片引擎，无需启动桌面或网页工作台。

### E-P1 · Alpha

从 Spectra 的 E-P1 入口生成刷机包。与 v0.8.0 相比，随包提供的 E-P1 机身补丁仅更新版本字段，补丁操作和目标固件哈希相同。已安装上一版的用户无需为此次改名重新刷机。AirDrop、物理暗房高清预览和自定义电子快门音仅适用于 OM-3。

### 验证范围与已知问题

已完成全新检出构建、OM-3 固件重建与安装回读、Spectra 网页及 Windows 打包、胶片像素与预览对照。无线接收兼容性、传输后退出、胶卷盒超级控制面板及触摸返回仍待真机复核。实际传输速度随手机网络占用和无线环境变化。

此前有 4 项固件静态检查和 2 项胶卷盒模拟器测试未通过，关闭 AirDrop 的对照版本也出现同类失败。本轮全新构建未重跑这 6 项。

## Nostalgia-OM v0.8.0 - 2026-12-14

**双机型预发布。请先核对机型，再下载对应工具。** 两款相机可以共用胶卷配方，升级文件不能互换。固件由用户在本机生成，下载包不含原厂镜像。

| 机型 | 选择的文件 | 需要的底版 | 生成的升级文件 |
| --- | --- | --- | --- |
| OM SYSTEM OM-3 · Beta | `Nostalgia-OM3-v0.8.0.zip` | OM-3 原厂 1.1 | `DCOLYMP/E1479999.BIN` |
| Olympus PEN E-P1 · Alpha | `Nostalgia-EP1-v0.8.0-Alpha.zip`，解压后打开 `E-P1.html` | E-P1 原厂 1.4 或 pen-ep-mods BODY 2.6 | `DCOLYMP/E0689999.BIN` |

### OM-3 · 日期后背

- 选中带彩虹条的物理卷，短按 **INFO** 切换日期后背，按 OK 确认。默认关闭，换卷和重启后保留。琥珀色七段数字按拍摄日期印入 JPEG 右下角，横竖拍自动转向。请配套更新 `GUIDES.BIN` 和 `A53BENCH.DAT`。
- 调整自定义取景显示启动时机，首次半按快门启用，改善进入菜单与回放时的画面切换。

### E-P1 · 首次预发布

- 新增 Fn 胶卷盒、简繁中文菜单、左键放大对焦、峰值和斑马纹。将 Fn 指派为「影像模式」，按 Fn 浏览 20 卷，按 OK 装卷，按 MENU 取消。
- 兼容 OM3MOD 胶卷包。物理卷通过 Y33 近似转换，不支持 OM-3 的 81 波段显影和日期后背。[使用指南](https://github.com/SengokuCola/Nostalgia-OM/blob/v0.8.0/docs/EP1.md) · [上游 pen-ep-mods 2.6](https://github.com/Ilia/pen-ep-mods/releases/tag/e-p1-v2.6)

### LookLab · 双机型

- [在线暗房](https://sengokucola.github.io/Nostalgia-OM/looklab/) 和 `LookLab-v0.8.0-Windows-x64.exe` 新增机型选择。E-P1 安装工具已内置，可直接选择底版生成刷机包。OM-3 桌面安装请另选 OM-3 ZIP。
- E-P1 专用导出仅保留所需配方和 Y33。双机共用胶卷卡请选择 OM-3 导出。修复较大的暗房引擎在导出时被遗漏的问题。

**测试范围**　日期后背已通过模拟器和 RAW 样片测试，E-P1 已校验两种底版生成的镜像一致。日期后背和 E-P1 本版读卡、拍摄、保存、关机记忆仍待真机验证。OM-3 仍有旧版的启动段加载顺序告警及部分选卷回归测试失败。非官方固件有导致相机无法启动的风险，请备份设置和卡上文件，避免混用两种升级包。降级可能重置自定义设置。

## Nostalgia-OM v0.7.1 - 2026-12-05

- **默认显示风格调整为原厂标准配色**：
  - 将首次安装或升级后的「显示风格（`齿轮菜单 -> 4. 信息 -> 显示风格`）」默认值由「经典黑红」改为「标准配色」（原厂 UI），保持原厂无打扰开机体验；需要自定义 UI 时可在菜单中随时切换至「经典黑红」或「拟物胶片」。
- **标准配色模式关闭胶卷盒 VSC 硬件访问加固**：
  - 修复原厂模式下关闭胶卷盒回收显存时，`fs_tile_panel` 与 `fb_rim_scanning` 仍访问已停用 EVF 锁存寄存器（`+0x2060`）的隐患，通道 `DMAEN == 0` 时直接跳过读取。

## Nostalgia-OM v0.7.0 - 2026-12-04

- **全新双风格自定义机内 UI（风格一「经典红黑」 / 风格二「拟物胶片机」 / 原厂「标准配色」）**：
  - 完整覆盖机背屏幕（TFT）与电子取景器（EVF）实时取景 HUD，支持光圈、快门、ISO、曝光补偿、M 档实时测光尺、胶片名称、画幅标尺、电量及 INFO 四档布局（全显 / 精简 / 极简 / 纯光学亮线取景框）切换。
  - 新增自定义超级控制面板（SCP 触控 + 实体拨轮/方向键），支持点击或按键直接调节白平衡、测光、对焦模式、过片锁、防抖、画幅比例与 HUD 样式，点击左上胶卷位直达走片窗胶卷盒。
  - 新增相机菜单「界面风格」开关（支持风格一、风格二与原厂标准配色随时无损切换并持久保存），并将「胶片滤镜」开关与胶卷盒长按 OK 双向实时同步。
- **硬件显示管线与稳定性加固**：
  - 底层重构双通道（TFT + EVF）VSC OSD1 硬件绑定与双调色板同步机制，兼容真机 EVF 实际寄存器值，并保持 `TFT <-> EVF` 切换、进出菜单及首次开机稳定无重启。
  - 修复原厂 UI 模式下打开胶卷盒时右侧残留自定义红黑 HUD 像素的问题，切入胶卷盒时强制刷新干净边框。
  - 引入 OM-3 UI SDK（`devkit/ui-sdk/`、`firmware/om3_sdk/`）及严格模拟器硬件护栏校验，覆盖冷启动、EVF/TFT 切换、胶卷盒、暗房显影与滤镜同步等全链路回归测试。
- **LookLab 暗房工作台 v0.7.0（一体化桌面端 & 默认物理胶卷库）**：
  - 桌面端内置「固件安装」工作区，合并原独立安装向导为单一便携版 `LookLab-windows-x64.exe`（免安装、免 Python），支持本地补丁包自动校验、安全写入 SD 卡（自动保留个人配方）并备份原厂恢复固件。
  - 改用纯 WASM LibRaw 进行本地 `.ORF` 解码，彻底修复图片加载偶发卡死问题；新增配方「恢复默认设置」入口并更新默认 20 卷物理胶片标准卡包（含 `PHYS.BIN` 与 `Pxx.PHF/Y33`）。

## Nostalgia-OM v0.6.1 · 2026-12-02

- **物理胶片暗房全链路大幅提速（热拍端到端从 `~16 s` 降至 `~4.8 s`，零画质损失）**：
  - **原厂增量 DCF / PlayDB 注册**：通过反汇编接入 OM-3 原厂 `DCFNUM_RECNUM → fwrite → DCFNUM_RECNODE → dcf_regist_file` 单文件增量注册路径，彻底告别每张 `~2.7 s` 全卡重扫，写卡与索引耗时从 `2.92 s` 降至 `~0.8 s`，成片立即可回放。
  - **解除 MN10300 CPU 0 前处理饥饿**：移除遗留的 `1.35 s` 废弃基准循环，并将重型显影绘制延后至派发 A53 之后开启，使前处理耗时从 `5.92 s` 骤降至 `0.62 s`。
  - **PHF v2 预烘焙 33³ LUT + ARM64 NEON 严格等价优化**：LookLab 导出的 `.PHF` 预烘焙 33³ 印相 LUT，同时在 A53 端为 `PASS1` 开启 `HOT_O3 + NEON`、在 `PASS2` 预烘焙 `YCbCr_Q7` 33³ LUT 并 4 像素向量化物理显影主循环（ARM64 百万像素实测 `PSNR = 72.7–73.5 dB`），A53 端计算耗时从 `4.74 s` 降至 `3.26 s`。
  - **后台自动预热与关闭自动取消**：开机处于物理胶卷模式或手动切入物理胶卷时，空闲 1.5 秒后静默唤醒 A53；手动关闭滤镜或切出物理胶卷时立即取消并安全关闭 A53，不白耗电。
- **暗房显影动画观感升级**：
  - **双缓冲彻底消除负片跳变**：分离初版 RAW 显影缓冲（`PREV1`）与最终物理成片缓冲（`PREV2`），扫光前后负片亮度反差零跳变。
  - **30fps 连续显影与 0.5 秒光帘扫光**：显影液阶段改用连续定点进度驱动消除卡顿，负片转正片扫光提速至 `0.5 s`，成片定格调整为 `0.7 s`。
- **LookLab & 一键安装器**：同步更新内置 `A53BENCH.DAT`（v0.6.1 优化引擎），并新增 Windows 一键固件补丁安装器（`installer/`）随 Release 自动构建发布。

## Nostalgia-OM v0.6.0 · 2026-11-30

- **机内 81 波段物理胶片暗房引擎 (`A53BENCH.DAT`)**：
  - 拍摄后由相机内部 64 位协处理器直接从 12-bit RAW 进行光谱乳剂、防光晕与颗粒冲洗，输出 20MP 物理胶片成片，并完整写入方向、焦距、光圈、快门、ISO、拍摄时间与镜头型号等 EXIF 信息（动态写入当前胶卷名称）。
  - 暗房即时显影预览升级为 4:3 无拉伸居中显示与 4×4 抗锯齿缩放，并按胶片工艺区分显影观感（C-41 / ECN-2 负片反转显影，E-6 / Instant 正像浮现），移除多余进度条。
- **CMOS 偏移合成模式 (`S2SHIFT.DAT`)**：
  - 支持机内 **28.3MP 四角偏移高像素合成** 与 **XPan 宽画幅拼接**，成片同样完整保留拍摄 EXIF；与物理胶片选卷自动互斥切换。
- **走片窗胶卷盒体验与稳定性升级**：
  - **光谱彩虹条**：开机首次打开胶卷盒即自动识别卡上 `.PHF` 物理胶卷并显示 16 段彩虹条，无需先半按快门。
  - **长按 OK 开关滤镜**：关闭滤镜后左侧胶卷罐与彩虹条变为黑白，且上下滚动切换胶卷时保持关闭状态。
  - **开盒预览、关盒纯净**：打开胶卷盒时右侧实时预览当前卷色调，关闭后自动恢复原厂中性 Live View 且不改动相机白平衡；重新打开胶卷盒立即恢复滤镜预览。
  - **快速切卷防重启**：为胶卷盒 `fb_apply` 加入单线程 250ms 节流合并与松键/确认补发，彻底消除快速连按上下键切卷导致的系统队列拥堵重启，同时修复折叠屏开机重启问题。
- **LookLab v0.6.0**：同步更新内置 `A53BENCH.DAT` 与暗房静态产物，发版流水线自动打包 `A53BENCH.DAT`、`S2SHIFT.DAT` 并同步构建上传 LookLab Windows 安装包。

## Nostalgia-OM v0.2.1 · 2026-11-25

- 合并 0.1.1-SL 的按卷 Sunlit 重着色，保留旧胶片库通过第 20 卷名称启用效果的方式。
- 合并 13R5 的换库修复。拨盘静止时会更新受影响的 COLOR 槽，半按快门会等更新完成再保存拍摄设置。

## Nostalgia-OM v0.2.0 · 2026-11-24

- **走片窗胶卷盒**：左边滚动选卷，右边实时查看完整构图。拨轮和方向键都能切换，选到即应用；按住 OK 可开关滤镜，对照当前画面。
- **取景和切卷更流畅**：改善连续拨轮和反向切换时的跟手感，减少预览卡顿和撕裂。胶卷盒仅在机背屏幕显示，举起相机仍可使用原来的电子取景器。
- **胶卷入口更顺手**：可从超级控制面板进入，也可以把前部色轮设为胶卷盒入口。
- **LookLab 暗房工作台**：可以给每卷自定义盒签和中文描述，整理常用胶卷、组合不同的胶卷盒。换卷时更新卡上的配方即可，原有的 `LOOKS.BIN` 仍可使用。

## At a glance

| Version | Released | What's new |
|---|---|---|
| [v0.40.2](#v0402) | 2026-11-19 | Smoother colour grain with less red-green speckle; grain made faster, so long bursts with Film Grain keep up |
| [v0.40.1](#v0401) | 2026-11-19 | Round film grain with fewer repeats; a film's WB Compensation shows in the super control panel (#88) |
| [v0.40](#v040) | 2026-11-19 | Crop modes XPan, 21:9 and 5:4; a black or white Border per film at every ratio; our own film grain (1–5, Grain Size); looks in live view as you adjust them; your own choice of screen info; faster looks and Halation; quick single shots (#85); new film sets in custom modes (#86); focus stacking with more lenses; LookLab knows all of it |
| [v0.40-beta3](#v040-beta3-test-version) | 2026-11-19 (test version) | Quick single shots with the debug log (#85) or Halation on; a new film set replaces the films cleanly in custom modes too (#86) |
| [v0.40-beta2](#v040-beta2-test-version) | 2026-11-18 (test version) | Three more screen-info rows: Subject Detection, Exposure Level Meter and Image Aspect, each hidden on its own |
| [v0.40-beta](#v040-beta-test-version) | 2026-11-18 (test version) | Crops back at switch-on (#83) with the frame lines at their edges; looks shown in live view as you adjust them; black borders (Border −5..+5) and the border at every ratio; your own choice of screen info; faster grain; our version on the Firmware Version screen; faster looks and two fixes (#82); focus stacking with more lenses (#79) |
| [v0.40-alpha](#v040-alpha-test-version) | 2026-11-17 (test version) | Crop modes XPan, 21:9 and 5:4; a white Border per film with a frame line in live view; our own film grain with strength 1–5 and Grain Size; safer start-up; Picture Mode stays open 30 s (#75) |
| [v0.30.4-alpha](#v0304-alpha-test-version) | 2026-11-17 (test version) | Fix: no reboot when switching films fast (#72); the color wheel's label names the page (#64); our looks kept out of video and S&Q (#68) |
| [v0.30.3](#v0303) | 2026-11-17 | Faster halation with a smoother fade; every dial click counted on the RGB / Mix pages, faster looks and saves (#69); a debug log that doesn't slow the shutter |
| [v0.30.2](#v0302) | 2026-11-17 | Fix: with Image Review on, Glow / Clarity / Halation photos no longer give a black review or freeze live view at the switch to a standard picture mode |
| [v0.30.1](#v0301) | 2026-11-17 | Fix: no more one-frame flash when leaving the B/W or WB Compensation row in Picture Mode |
| [v0.30](#v030) | 2026-11-16 | Color Mix and RGB curves on the camera; the 20 films regraded with them (CURVES.BIN); a new Picture Mode order; films ready at switch-on; fixes for live dial turns, a video freeze and Noise Filter's "*" |
| [v0.29.5](#v0295) | 2026-11-15 | Custom modes keep their own copy of everything: films, all their changes and the picture settings |
| [v0.29.4](#v0294) | 2026-11-15 | Fixes: Picture Mode stars and saving on leaving it; a film's Custom WB Kelvin kept in the WB screen |
| [v0.29.3](#v0293) | 2026-11-14 | The Delete button takes a function while shooting (photo and video) |
| [v0.29.2](#v0292) | 2026-11-14 | Fix: custom modes (C1–C5) keep their own films and no longer change yours |
| [v0.29.1](#v0291) | 2026-11-13 | Fix: the films load with no card in the camera |
| [v0.29](#v029) | 2026-11-13 | Films, edits and Extras kept in the camera's own memory, so any card works; GUIDES / LABELS / TONES built into the firmware; a card brings in only films the camera never had; the colour-matched standard 20 |
| [v0.29-beta](#v029-beta-test-version) | 2026-11-13 (test version) | Films, edits and Extras kept in the camera's own memory, so any card works; GUIDES / LABELS / TONES built into the firmware; a card brings in only films the camera never had; the 20 films redesigned |
| [v0.28](#v028) | 2026-11-12 | Halation; split toning 0–10 with Tone Balance; WB remembered per film; Blacks / Whites as one grid (±7); the film as set in each photo's code; the Control Panel knows all of it |
| [v0.28-alpha](#v028-alpha-test-version) | 2026-11-12 (test version) | Halation; split toning 0–10 with Tone Balance; WB remembered per film; Blacks / Whites as one grid (±7). The Control Panel isn't updated yet |
| [v0.27.1](#v0271) | 2026-11-11 | Fixes a rare freeze at switch-on: the films load at the first half-press again |
| [v0.27](#v027) | 2026-11-11 | All four arrow keys in Button Function; Creative Dial modes with a film per position; the film's name and recipe in every JPEG |
| [v0.26.2](#v0262) | 2026-11-09 | Films load at power-on; the dials step through the films; fix for a freeze with Film Grain and RAW+JPEG |
| [v0.26.1](#v0261) | 2026-11-09 | WB shift up to ±7 per film; the 20 film sims tuned from colour-checker photos |
| [v0.26](#v026) | 2026-11-09 | Split toning: Shadows and Highlights pages |
| [v0.25](#v025) | 2026-11-09 | Fast colour film grain; WB grid and Glow rows; settings kept over power off; 20 new film sims |
| [v0.24.1](#v0241) | 2026-11-08 | Films in the Picture Mode list; the look's settings as Picture Mode rows |
| [v0.24](#v024-withdrawn) | 2026-11-08 | Withdrawn the same day (Film Grain High restarted the camera); use v0.24.1 |
| [v0.22](#v022) | 2026-11-07 | Sharpness per look |
| [v0.21](#v021) | 2026-11-06 | Film grain on colour photos; looks saved on purpose; the `*` |
| [v0.20](#v020) | 2026-11-05 | Film page and Extras page on the colour wheel |
| [v0.19](#v019) | 2026-11-05 | Profiles become Looks |
| [v0.18](#v018) | 2026-11-05 | The wheel opens on the Profiles page |
| [v0.17](#v017) | 2026-11-05 | Profile names under the wheel |
| [v0.16](#v016-test-16--16b) | 2026-11-05 | Profile bank: 5 profiles for each COLOR |
| [v0.15](#v015), [v0.11](#v011) | test builds | First on-camera pages: Hue, Light, WB / Blacks / Whites |

Versions are named v0.N from v0.18 on. Earlier builds were called "test N" while they were tried on the camera; the
same number is used here (test 17 = v0.17).

## v0.40.2
2026-11-19. v0.40.1 plus smoother colour grain, made faster; camera-tested (the build before its release name).
- **Smoother colour grain:** the grain's colour speckle is now made on every row instead of every other row, so it has
  no 2-row steps (they showed as faint bands in Coarse's colour, also in camera photos), and at Coarse the colour
  specks are the size of the brightness clumps, a little finer than before.
- **Less red-green:** the red-green colour speckle is about half as strong as the blue-yellow, as in real colour film
  (measured on public-domain 35 mm scans). The brightness grain, its strength and the sizes are unchanged.
- **Faster grain:** the camera makes the grain picture for each photo with about 17 to 25 % less work than the first
  test of this grain, and 5 to 12 % less than v0.40.1 (emulator count). A long fast burst with Film Grain had rebooted
  the camera with that first test; with this build it worked (camera-tested).
- **LookLab:** the grain preview has the new colour grain.
  Details: [release notes](releases/v0.40.2/NOTES.md).

## v0.40.1
2026-11-19. v0.40 plus two changes, camera-tested together (the build before its release name).
- **Round film grain:** Medium and Coarse were built from little squares (fine horizontal and vertical lines up close);
  the clumps are now round and soft and the grain repeats about five times less. Strength, colour and the Fine size
  are unchanged; Coarse is a touch bigger and softer.
- **A film's WB Compensation is the camera's own** (#88, reported by novaldemar): picking a film sets it, so the super
  control panel shows it; a change made there stays with the film (with a "*"), and resetting the film brings its own
  back. The camera keeps one compensation per WB mode, and its own picture modes (Natural, Vivid…) keep what the last
  film set.
- **Fixed:** a new film set that changed the film on screen left the old film's white balance in the camera (#88).
- **LookLab:** the grain preview uses the round grain; the WB Compensation help explains the change.
  Details: [release notes](releases/v0.40.1/NOTES.md).

## v0.40
2026-11-19. Everything from the v0.40 test versions below (alpha, beta, beta2, beta3) and v0.30.4-alpha, camera-tested
in each of them; the firmware is v0.40-beta3's under its release name (the Firmware Version screen shows "0.40").
- **Crop modes: XPan (65:24), 21:9 and 5:4**, saved at that shape (RAW keeps the whole sensor), with live view, the
  frame lines, grid, focus target and histogram to match; back as soon as the camera starts (#83). Idea from Caduceus
  for the E-P7 (cakelesscoder).
- **Borders:** a Border row per film, −5 (black) to +5 (white), all round at every aspect ratio, JPEG only.
- **Our own film grain:** Off and 1 to 5 with a Grain Size row (Fine, Medium, Coarse).
- **Looks in live view as you adjust them:** split toning, Split Tone Balance, RGB curves and B/W.
- **Your own choice of shooting-screen info:** 17 tick rows in Information 1, 2 and 3 (rear screen).
- **Faster:** looks and film switching (#82, by crombach), Halation (the shorter fade from before v0.30.3, about a third
  faster, and it pauses while you half-press), grain.
- **Picture Mode open 30 s** (#75, #76, by crombach); **focus stacking with more lenses** (#79, by Bensonson); the
  Caduceus version on the Firmware Version screen; the color wheel's label names the page (#64, #70, by crombach).
- **Fixed:** switching films fast rebooted the camera (#72); quick single shots waited for the card with the debug log
  on (#85); a new film set left the old colours in custom modes (#86); our looks reached video and S&Q (#68, #73, by
  crombach); a flash between the WB table and Highlight & Shadow (#82).
- **LookLab:** crop previews, the black and white Border, Film Grain 1–5 with Grain Size, the Halation fade as on the
  camera, a preview matched to the camera (calibration cards on the OM-3), and a "?" help box beside every setting.
- **The tour** shows the crop modes, the Border, our grain, screen info and the Firmware Version screen.
  Details: [release notes](releases/v0.40/NOTES.md).

## v0.40-beta3 (test version)
A test version (a GitHub pre-release; v0.30.3 stays the current version): v0.40-beta2 plus three fixes. Camera-tested
2026-11-19 (the build before its release name).
- **#85:** in Single and Silent Single, a quick second press no longer waits for the card when `DEBUG.TXT` is on: the
  debug log saves in the background.
- **Halation:** back to the shorter fade from before v0.30.3 (about a third faster on photos with a glow), and it
  pauses while the shutter is half-pressed, so quick single shots fire.
- **#86:** a new `LOOKS.BIN` replaces the films cleanly in every mode, custom modes included (before: the new names
  with a "*" over the old films' colours). Each mode keeps its film numbers, picture mode and Save Settings; changes to
  films the new set left alone are kept.
- The debug log times the camera's wait at each press and Halation's work. The Firmware Version screen shows "0.40-b3".

## v0.40-beta2 (test version)
A test version (a GitHub pre-release; v0.30.3 stays the current version): v0.40-beta plus three more rows to choose
from on the shooting screen. Camera-tested 2026-11-18 (the build before its release name).
- **Three more screen-info rows:** Information 1, 2 and 3 now have 17 tick rows. **Subject Detection**, **Exposure
  Level Meter** and **Image Aspect** each get their own row: AF Mode now hides only S-AF / C-AF, Exposure Comp. only
  the number, Record Mode only the picture quality. Your choices are kept; an item that now has its own row shows
  again until you untick that row.
- The Firmware Version screen shows "0.40-b2" (the full name is one letter too long beside a Lens line).
- For developers: the photo code kit reads a black Border as black.

## v0.40-beta (test version)
A test version (a GitHub pre-release; v0.30.3 stays the current version): v0.40-alpha plus the changes below and two
pull requests, by [crombach](https://github.com/crombach) and [Bensonson](https://github.com/Bensonson). Every part
camera-tested on its own (2026-11-18), then the package as a whole.

- **Crops back at switch-on** ([#83](https://github.com/androidfanman/caduceus-om3/issues/83), reported by crombach):
  XPan, 21:9 and 5:4 are there as soon as the camera has started, with no half-press. The camera still saves the plain
  ratio with a note of the crop.
- **The frame lines follow the crop:** the camera's green frame lines sit at the crop's edges, on the rear screen and
  in the viewfinder.
- **Looks in live view as you adjust them:** split toning, Split Tone Balance, the RGB curves and B/W follow each dial
  click, without a half-press.
- **Black borders:** the Border row runs from −5 (black) to +5 (white). At 3:2, 16:9, 1:1 and 3:4 the border is now
  inside the photo on all four sides, and it reaches the edge of the camera's preview in each JPEG.
- **Your own choice of shooting-screen info:** Information 1, 2 and 3 (Custom menu → 4. Information → Camera Info
  Settings) get 14 more tick rows; an unticked item leaves that display. Rear screen only.
- **Faster film grain**, and **our version on the camera's Firmware Version screen**.
- **Faster looks and two fixes** ([#82](https://github.com/androidfanman/caduceus-om3/pull/82)): film switching and
  dial clicks do less work; no flash between the WB table and Highlight & Shadow; Border, Glow, Halation, Tone Balance
  and Film Grain step the same way as Contrast.
- **Focus stacking with more lenses** ([#79](https://github.com/androidfanman/caduceus-om3/pull/79)).
- Shading is the camera's own. LookLab doesn't know the black Border, the grain or the crops yet.
  Details: [release notes](releases/v0.40-beta/NOTES.md).

## v0.40-alpha (test version)
A test version (a GitHub pre-release; v0.30.3 stays the current version): v0.30.4-alpha plus crop modes, photo
borders, our own film grain, start-up safety checks and one pull request by [crombach](https://github.com/crombach).
Firmware camera-tested (2026-11-17, v0.40 alpha test 1; only its name was changed).

- **Crop modes: XPan (65:24), 21:9 and 5:4** as Image Aspect choices on the super control panel and in the menus. JPEGs
  are saved at that shape (5184 × 1920, 5184 × 2224, 4864 × 3888); RAW keeps the whole sensor with the crop marked.
  Live view, the grid, the focus target and the histogram fit the crop; image review and playback label it with its
  quality. At switch-on the camera shows 16:9 or 4:3 until the first half-press, then the crop is back. Idea from
  Caduceus for the E-P7 (cakelesscoder).
- **A white Border per film:** a Picture Mode row, 0 to 5, the same width on every side, JPEG only. A frame line in
  live view shows it from the first half-press (not in video).
- **Our own film grain:** Film Grain Off and 1 to 5 (a film's Low / Med / High become 2 / 3 / 5) and a Grain Size row
  (Fine, Medium, Coarse). Highlights stay white and Halation keeps its glow with grain on.
- **Picture Mode stays open 30 s** ([#75](https://github.com/androidfanman/caduceus-om3/issues/75),
  [#76](https://github.com/androidfanman/caduceus-om3/pull/76)): with no key, dial or tap it closed after 8 s; other
  screens keep 8 s.
- **Safer start-up:** live view's first set-up and the crop's return check the camera's own "ready" signal before
  they reach code of ours that loads later while the camera starts. Never seen to cause a problem; a precaution.
- LookLab doesn't know the Border, the grain strength and size, or the crops yet.
  Details: [release notes](releases/v0.40-alpha/NOTES.md).

## v0.30.4-alpha (test version)
A test version of v0.30.4 (a GitHub pre-release; v0.30.3 stays the current version): v0.30.3 plus one fix and two
pull requests by [crombach](https://github.com/crombach). Firmware camera-tested (2026-11-17, test 5; only its name
was changed).

- **Fix: switching films fast rebooted the camera** ([#72](https://github.com/androidfanman/caduceus-om3/issues/72)):
  after every step in the Picture Mode list (and on the super control panel's dial) the firmware wrote which film each
  COLOR holds into the camera's memory, many times a second when the arrow was held. It now writes it once, as the
  list closes. Switching the camera off with the list still open keeps the film from before (as before v0.30).
- **The color wheel's label names the page** ([#64](https://github.com/androidfanman/caduceus-om3/issues/64),
  [#70](https://github.com/androidfanman/caduceus-om3/pull/70)): Sat, Hue, Lum or Tint instead of "Vivid", with
  "Saturation [INFO]" / "Sat. All [INFO]" guides; off Saturation the front dial skips Color All.
- **Our looks for photos only** ([#68](https://github.com/androidfanman/caduceus-om3/issues/68),
  [#73](https://github.com/androidfanman/caduceus-om3/pull/73)): video and S&Q no longer get split toning, Tone
  Balance, RGB curves, Glow or Art Effects. Photos unchanged.
  Details: [release notes](releases/v0.30.4-alpha/NOTES.md).

## v0.30.3
v0.30.2 plus faster halation, one pull request by [crombach](https://github.com/crombach) and a debug log fix. Firmware
camera-tested (2026-11-17, test 3; only its name was changed).

- **Faster halation:** a Halation photo saves much quicker (about half the work; the same photo as before in the
  emulator, until the fade below). Idea from Caduceus for the E-P7 (cakelesscoder).
- **A smoother halo:** at higher strengths the halo fades out gradually over about twice the distance instead of
  stopping; near the light it looks as before. LookLab's preview follows.
- **Every dial click counts on the RGB and Mix pages** ([#69](https://github.com/androidfanman/caduceus-om3/pull/69)):
  fast turns no longer skip values; the curve picture redraws about three times faster; split toning / RGB curves
  and saving films and curves run faster with the same results.
- **Fix: the debug log slowed the shutter:** with `DEBUG.TXT` on, the log is now written when you let go of the shutter
  (not at the half-press, and not right after a burst), so the shutter fires on time and bursts stop when you let go.
  Reported by flrvr.
  Details: [release notes](releases/v0.30.3/NOTES.md).

## v0.30.2
v0.30.1 plus one fix. Firmware camera-tested (2026-11-17, test 1; only its name was changed).

- **Fix: black review picture, then a frozen live view** ([#65](https://github.com/androidfanman/caduceus-om3/issues/65),
  probably [#27](https://github.com/androidfanman/caduceus-om3/issues/27)): with Image Review on, a photo with Glow,
  Clarity or Halation showed a black review picture, and the Creative Dial to a standard picture mode then froze
  live view. Our effect route no longer reaches a shot's small extra pictures (the review picture among them), as the
  camera does for its own effects. The photo keeps its Glow / Clarity / Halation; the review and the playback screen
  show the film without them. Trigger found by flrvr; the cause found first by Caduceus for the E-P7 (cakelesscoder,
  its "Rec View fix").
  Details: [release notes](releases/v0.30.2/NOTES.md).

## v0.30.1
v0.30 plus one fix. Firmware camera-tested (2026-11-17, test 1; only its name was changed).

- **Fix: the menu flash in Picture Mode** ([#66](https://github.com/androidfanman/caduceus-om3/issues/66),
  [#67](https://github.com/androidfanman/caduceus-om3/pull/67), by [crombach](https://github.com/crombach)): leaving
  the B/W row or the WB Compensation row showed the old row's title and a box with its icon for one frame. The bottom
  bar now comes back only after the next row's values are on screen.
  Details: [release notes](releases/v0.30.1/NOTES.md).

## v0.30
v0.29.5 plus two new colour tools, the 20 films regraded with them, and four pull requests by
[crombach](https://github.com/crombach). Firmware camera-tested (2026-11-16, test 13; only its name was changed).

- **Color Mix:** a new Picture Mode row. Make red, green or blue stronger or weaker, or turn it toward its neighbour:
  each colour is a dot on a ring, the front dial turns it (Hue), the rear dial moves it out or in (Sat), INFO picks the
  colour. Greys stay grey. Photos only.
- **RGB curves:** a new row with a tone curve for each of red, green and blue, five points from black to white, −7 to +7
  each. INFO picks the channel. Photos only.
- **The 20 films regraded** with Color Mix and RGB curves against scans of the real films, in a new optional card file,
  `CURVES.BIN`: put it in `OM3MOD` and the camera takes it once at a half-press. Curves or a mix you changed on a film
  stay yours.
- **A new Picture Mode layout:** rows in the order the camera works on a photo, five a page, each with its own picture,
  and clearer names (Split Tone Balance, WB Compensation, Glow Effect, Halation Effect).
- **Films ready at switch-on** ([#56](https://github.com/androidfanman/caduceus-om3/pull/56)): the films and your
  changes load from the camera's memory as it starts, in every mode; card files are still read at the first
  half-press.
- **Fix: live mode-dial turns** ([#54](https://github.com/androidfanman/caduceus-om3/issues/54),
  [#59](https://github.com/androidfanman/caduceus-om3/pull/59)): turning between a custom mode and P / A / S / M no
  longer changes your COLOR profiles or puts a "*" on them; each mode keeps its own film, B counts as a mode, and the
  shooting screen no longer flashes "COLOR1*" during a turn.
- **Fix: video freeze** ([#53](https://github.com/androidfanman/caduceus-om3/issues/53),
  [#55](https://github.com/androidfanman/caduceus-om3/pull/55)): a half-press soon after switching on in video could
  freeze the live image; video and S&Q now do no film work.
- **Fix: Noise Filter's "*"** on a COLOR without a film now follows the camera's own Noise Filter setting, as the
  COLOR's own "*" does (with the camera on Off, Off starred the row and Standard the COLOR).
- **Debug log:** `CADLOG.TXT` is a clear, complete report (what loaded, each COLOR's film, each custom mode, the
  camera's own settings, the last 32 shutter presses).
- **LookLab** edits Color Mix and RGB curves with the camera's maths, follows the new menu order and saves `CURVES.BIN`;
  the tour shows the new rows. For developers: an emulator test suite run before every pull request
  ([#57](https://github.com/androidfanman/caduceus-om3/pull/57), [#58](https://github.com/androidfanman/caduceus-om3/pull/58),
  [#63](https://github.com/androidfanman/caduceus-om3/pull/63)).
  Details: [release notes](releases/v0.30/NOTES.md).

## v0.29.5
v0.29.4 plus one change. Firmware camera-tested (2026-11-15, builds p1 and p2; only its name was changed).

- **Custom modes keep their own copy of everything:** Assign › Set now copies into that custom mode the films, every
  change made to them (all our rows) and the camera's own picture settings (Contrast and the rest). Nothing you do in
  another mode changes it: not an edit, not a film reset, not a film pick. P / A / S / M share one set and keep their
  own changes (v0.29.4 could lose a Contrast change in P after a trip through a custom mode). Assign › Reset puts a
  custom mode back to the films as built.
- **Changes made inside a custom mode follow its Save Settings**, as the camera's own settings do: on Reset (the
  default) they are forgotten when you turn the dial away or switch off, and the mode comes back as assigned; on Hold
  they stay. Until now our rows kept every change.
- **After updating, Assign your custom modes once** so each gets its full copy.
  Details: [release notes](releases/v0.29.5/NOTES.md).

## v0.29.4
v0.29.3 plus two pull requests' fixes and a clean-up. Firmware camera-tested (2026-11-15, build t1; only its name was
changed).

- **Picture Mode stars and saving** ([#46](https://github.com/androidfanman/caduceus-om3/pull/46), by
  [crombach](https://github.com/crombach)): a row gets a "*" only when it differs from its profile's or film's default
  (a WB change no longer stars HSL; the Blacks / Whites and WB rows get theirs; Noise back to Std clears it); a changed
  film shows "FILM n*" on the shooting screen; leaving Picture Mode saves, so a power-off right after keeps your change;
  Halation has no stray center dot and a negative Whites shows "-".
- **Film Custom WB kept** ([#48](https://github.com/androidfanman/caduceus-om3/pull/48), by
  [buburun](https://github.com/buburun)): on a film with Custom WB, OK on CWB in the WB screen keeps the film's Kelvin
  (it jumped to an old value and starred the film).
- **Clean-up** ([#45](https://github.com/androidfanman/caduceus-om3/pull/45), by crombach): the card save code v0.29.1
  replaced is removed. No change you can see.
  Details: [release notes](releases/v0.29.4/NOTES.md).

## v0.29.3
v0.29.2 plus one feature. Firmware camera-tested (2026-11-14, build d1; only its name was changed).

- **Remappable Delete button** ([#37](https://github.com/androidfanman/caduceus-om3/issues/37),
  [#40](https://github.com/androidfanman/caduceus-om3/pull/40), by [crombach](https://github.com/crombach)): in photo
  and video mode, Button Function has a Delete row (the trash can, after ▼) with the same choices as Fn. Playback erase
  and text entry are unchanged; set to Off, Delete works as before (for example Multiple Exposure's frame delete).
  Details: [release notes](releases/v0.29.3/NOTES.md).

## v0.29.2
v0.29.1 with one fix. Firmware camera-tested (2026-11-14, build k6; only its name was changed).

- **Fixed: custom modes changed films** ([#41](https://github.com/androidfanman/caduceus-om3/issues/41)). A custom mode
  (C1–C5) swaps in its saved picture settings; the film stayed selected, so the camera shot the film mixed with them,
  and the next film pick saved them into the film (a "*"). Now each film keeps its own settings in every mode.
- **Custom modes keep their films:** Assign notes the films in use (and which COLOR); turning to that custom mode brings
  them back at once, P / A / S / M keep theirs, also through power off / on. Save Settings: Hold keeps the films picked
  in that mode; Recall brings a custom mode's films into the mode you're in. Assign your custom modes once after
  updating.
- The Creative Dial's film memory (v0.27) now acts only when the Creative Dial itself is turned.
  Details: [release notes](releases/v0.29.2/NOTES.md).

## v0.29.1
v0.29 with one fix. Firmware camera-tested (2026-11-13, build n1; only its name was changed).

- **Fixed: no films without a card** ([#38](https://github.com/androidfanman/caduceus-om3/issues/38)). With no card in
  the camera, v0.29 never loaded the films (the Picture Mode list showed only COLOR 1–4), because the load at the first
  half-press still waited for a card. Now the films, your changes and the Extras load from the camera's own memory with
  or without a card. If a card with new films isn't ready yet at that first half-press, the camera takes them at the
  next switch-on.
- The films still load at the first half-press, not at switch-on (planned; it needs a safer way than the v0.26.2 /
  v0.27 automatic load, which could rarely freeze the camera at start-up).
  Details: [release notes](releases/v0.29.1/NOTES.md).

## v0.29
Films in the camera's own memory, so any SD card works. Firmware camera-tested (2026-11-13, build f2, the same
firmware as v0.29-beta; only its name was changed). Everything from the [v0.29-beta](#v029-beta-test-version) test
version, with these differences:

- **Films:** the optional `LOOKS.BIN` and the Control Panel's standard 20 are the **colour-matched films** (18 films
  graded against film scans of a colour chart, plus CineStill 800T and Kodachrome 64; owner, 2026-11-13), not the
  beta's signature redesign. The looks are new and not yet shot on a camera.
- **Control Panel:** v0.29's card rules under Install and Export; the Shadows / Highlights wheels drawn and read as on
  the camera; a film from your own LUT or Lightroom preset (both live since 2026-11-13).
- **Guides:** the install guide, using guide, FAQ and Control Panel guide describe the v0.29 card (copy only
  `DCOLYMP`; `LOOKS.BIN` brings films in once; nothing written back) and going back to older versions.
  Details: [release notes](releases/v0.29/NOTES.md).
- **Tour page (the same day, after the release):** [a tour](https://androidfanman.github.io/caduceus-om3/), now the site's front page, of the films and
  every Picture Mode setting on the camera's own screens (the firmware in the om-emu emulator; the colour wheel drawn in,
  as the emulator can't draw it), each with a before / after photo from LookLab's preview, what v0.29
  changes, the arrow keys and Creative Dial in Button Function, and Help: how to send a debug log, with Report a
  problem and GitHub links in its top bar. Linked from the README and the guide pages. Pictures made by `research/showcase/make.sh`. LookLab is at
  [/looklab/](https://androidfanman.github.io/caduceus-om3/looklab/) as before (the front page used to forward there).
- **LookLab (the same day):** the Control Panel is now called **LookLab** (its address, `/looklab/`, is unchanged), in the
  tour's look: the same dark colours, fonts (Archivo, IBM Plex Sans / Mono, kept with LookLab, so nothing is fetched
  from another site) and rounded buttons; links to the tour, install guide and FAQ in its footer.

## v0.29-beta (test version)
A test version of v0.29 (a GitHub pre-release; v0.28 stays the current version). Firmware camera-tested (2026-11-13,
build f2; only its name was changed). Research and design by iancw ([#35](https://github.com/androidfanman/caduceus-om3/issues/35),
[#36](https://github.com/androidfanman/caduceus-om3/pull/36)).

- **Films in the camera's own memory:** the 20 films, the changes made on the camera and the Extras settings live in
  a block in the camera's settings memory (store M, a part OM's firmware 1.1 doesn't use), saved by the camera when it
  goes back to shooting from a menu or Picture Mode and at switch-off. The first start copies the card's `LOOKS.BIN`,
  `EDITS.BIN` and `BUNDLES.BIN` in once; after that a card without them, or a blank card, still has the films.
  Camera-tested: a probe first (a marker kept over two battery pulls, the camera's own settings unchanged), then the
  films over battery pulls, a card without films and a card with no `OM3MOD` folder.
- **GUIDES.BIN, LABELS.BIN and TONES.BIN built into the firmware:** card copies are ignored; a card with nothing of
  ours works in full (Glow and grain camera-tested).
- **New films from a card:** the camera takes a `LOOKS.BIN` only if it never had that set of films (any change in the
  Control Panel makes it new), keeping the selection, the Extras and the changes to films that didn't change; an old
  card is ignored. Camera-tested with a Control Panel export.
- **No copies on the card:** the camera no longer writes `LOOKS.BIN`, `EDITS.BIN` or `BUNDLES.BIN` (owner's choice); the
  Control Panel can't read on-camera changes from the card any more.
- **Debug log:** where the films came from, and missing film files are normal now.
- **The 20 films redesigned** (the optional `LOOKS.BIN`, and the Control Panel with v0.29): "signature" looks compared
  with real photos taken on each film (Wikimedia Commons); CineStill 800T sets Custom WB 3200 K with Halation 3,
  CineStill 400D Halation 2; Cuban Negative reworked. Camera-tried on the owner's OM-3 since 2026-11-12.
- `firmware/patch.py`: a version without card files makes only `DCOLYMP` and says so. Details:
  [release notes](releases/v0.29-beta/NOTES.md).

## v0.28
Halation, finer split toning, a WB for every film, Blacks / Whites as one grid, and the film as you set it in each
photo's code. Firmware camera-tested (2026-11-12, build pc1; only its name was changed). Everything from the
[v0.28-alpha](#v028-alpha-test-version) test version, plus:

- **The film in the photo, as you set it:** the om3.1 code in each FILM photo's EXIF now holds the film as it was set
  when the photo was taken (the changes made on the camera, Halation, Tone Balance, Blacks / Whites to ±7 and the
  camera's WB at that moment), read at the half-press before the shot. It stays om3.1: split toning is written in the
  old whole steps (older readers still read it, half a step lower where v0.28 has a half step), with the half steps in
  the last spare byte. Before, the code held the film as built in the Control Panel. Readers updated: the Control
  Panel, `firmware/photocode.py` and the photo code kit (`docs/PHOTO_CODE.md`).
- **Control Panel:** Halation (slider and preview), the Shadows / Highlights wheels 0–10 and a Tone Balance slider
  (previewed), a WB mode per film (with Kelvin for Custom WB; previewed as if the photo was taken in daylight), and
  Blacks / Whites on their own grid to ±7. The firmware choice under Export defaults to **v0.28 or later**; older
  choices leave the new settings out and say which looks lose something.
- **Fix:** the photo code's text was 2 bytes longer than its buffer (harmless padding took them since v0.27).
- **Control Panel, the same day:** **Share** and **Share looks** also show the **recipe code** of a film (or of all 20,
  one per line), the same code the camera writes into photos, to copy and post anywhere; Halation explains when the
  preview photo is too bright for it (as on the camera), and Tone Balance when the film has no split tone. The WB mode picker leaves out One-touch 1–4 (owner). The preview shows Halation on night photos full of lights too
  (the sample night streets), toned down; the camera's own halation is unchanged.
- **Control Panel, 2026-11-13: the Shadows / Highlights wheels as on the camera.** The strength 0–10 sits on the
  wheel's −5…+5 scale as the camera draws it (0 at the inner edge, 5 on the dashed circle, 10 at the outer edge; the other
  colours at the inner edge), and reads ±0, +1 … +9, 10 as the camera's readout. Before, 0 sat on the dashed circle.
- **Control Panel, 2026-11-13: a film from your own LUT or Lightroom preset.** **From LUT / preset…** (or Open…)
  takes a `.cube` LUT or a Lightroom preset (`.xmp`, `.lrtemplate`), finds the camera settings that come closest on a
  set of test colours, and shows the grade and the film side by side with a Close / Fair / Rough match. Preset Grain,
  Vignette and Clarity carry over; Log-video LUTs are flagged. An approximation; the file stays in the browser.
- **Control Panel, 2026-11-13: colour-matched films and a new standard 20.** 18 films graded against film scans of
  a colour chart (the real film's colours, relative to the other films shot the same day), with the camera model:
  Portra 160 / 400 / 800, Gold 200, ColorPlus 200, Ektar 100, Ektachrome E100, Velvia 50, Provia 100F, Pro 400H,
  Superia 400, Fuji C200, Fujifilm 200, and five new films: Fujifilm 400, Natura 1600, NHG II 800, NPS 160, Pro 160S
  (67 films). **Film sims** has **Colour matched** and **Hand-tuned** filters, and a tag on the matched films. The
  standard 20 (first visit, **Reset looks to standard**) are now these 18 + CineStill 800T and Kodachrome 64. Not
  camera-tested yet; the release's `LOOKS.BIN` keeps the earlier 20, and your own list in the Control Panel is kept.
- Not planned after all (owner): custom crop modes (set aside), exposure and ISO per film.

## v0.28-alpha (test version)
A test version of v0.28 (a GitHub pre-release; v0.27.1 stays the current version). Firmware camera-tested
(2026-11-12, build g5; only its name was changed). The Control Panel isn't updated for these features yet.

- **Halation:** the red glow around bright lights of cinema film, as its own Picture Mode row "Halation" (0–5, with or
  without Glow, a 0–5 bar). A soft two-layer glow that fades in bright daylight scenes; works with grain and bursts.
  Saving with Halation on takes a little longer. Method after Caduceus for the E-P7 (cakelesscoder); our own code.
- **Split toning:** the Shadows and Highlights wheels run 0–10 in half steps (10 = v0.27's +5, so films keep their
  look) and only add a colour (no more "opposite colour" below 0). New **Tone Balance** row under HSL (−5..+5: minus
  the shadow colour reaches further, plus the highlight colour).
- **WB per film:** each FILM and COLOR remembers the WB last used with it (mode, Custom WB Kelvin) and brings it back
  when picked; one with no WB of its own gets Auto.
- **Blacks / Whites grid:** one row with a grid like the WB shift grid instead of two sliders (Blacks left / right,
  Whites up / down), −7..+7 each with the same step. Its cell shows a new "B/W ±" icon over the values; at 0 / 0 the
  B/W and WB rows show their icon alone, bigger.
- **The `*`:** a changed film's star now also counts split toning, Halation, Tone Balance and WB, and shows on the super
  control panel (FILM N\*).
- **Going back to v0.27.1:** set Blacks / Whites within ±5 on COLOR 1–4 first; copy v0.27.1's own `GUIDES.BIN` and
  `LABELS.BIN`. Details: [release notes](releases/v0.28-alpha/NOTES.md).
- Developer side: more code space (the button-picture area sized to fit; section 6 probed further), `patch.py` and
  `research/setup.sh` sort test versions (v0.28-alpha before v0.28).

## v0.27.1
A fix for a rare freeze at switch-on. Firmware camera-tested (2026-11-11, build na1).

- **The freeze:** now and then, at switch-on, the live view started but nothing else loaded, and the power switch
  didn't turn the camera off (a battery pull fixed it). It was sporadic, and likelier after moving the Creative Dial
  while the camera was off. The cause, as far as we can tell: the automatic film load from v0.26.2, which read the card
  and refreshed the camera's settings while the camera was still building its start screen.
- **The fix:** that automatic load is gone. Your films load at your **first half-press** after switching on, as up to
  v0.26.1. Until then the screen may show the plain COLOR look. The Creative Dial's mode and film also follow at that
  half-press (or at a dial turn).
- Everything else is as v0.27. The photo code kit download now includes a real camera sample photo.
- **Card files:** `GUIDES.BIN` is new (always copy it with the firmware). `LABELS.BIN`, `TONES.BIN` and the optional
  `LOOKS.BIN` are as v0.27.

## v0.27
Your buttons, your Creative Dial, and the film saved in every photo. Firmware camera-tested (2026-11-11, build dr7).

**Buttons**
- **All four arrow keys in Button Function:** with the arrow pad (✥) on Direct Function, ▲ ◀ ▶ ▼ each have their own
  row with the full list of functions (before, ▲ and ◀ were fixed to exposure compensation and AF area). The rows
  are in the camera's order, the arrows together; under Off and [·:·] they grey out as the camera's own ▶ / ▼ do.
  The ✥ choice shows a ▲◀▶▼ picture for Direct Function. Built on the assignable up key research by
  [ryanbughuang](https://github.com/androidfanman/caduceus-om3/pull/26) ([#9](https://github.com/androidfanman/caduceus-om3/issues/9)).
- **Creative Dial modes** ([#21](https://github.com/androidfanman/caduceus-om3/issues/21)): four new rows in Button
  Function, **CRT, ART, COLOR and MONO**, one per position of the front Creative Dial. Each can be Normal (its usual
  mode), CRT, ART, COLOR or MONO. Every position set to COLOR remembers its own COLOR 1–4 or FILM 1–20: pick a film
  as usual while the dial is there, and turning back to that position brings it back. So all four positions can be
  COLOR, each with a different film.
- **Switching on:** a position's mode and film take effect at the first half-press or dial turn after the camera
  starts. (Test builds that switched it at start-up froze the camera when the dial had been moved while it was off,
  so that was left out.)
- **The new rows look like the camera's own:** the CRT / ART / COLOR / MONO names and the values (Normal, CRT, ART,
  COLOR, MONO) are drawn in the camera's style and size.
- **Body pictures that point to the right control:** beside the ▲ ◀ ▶ ▼, L-Fn and Creative Dial rows, the camera's
  body picture highlights that control and its line goes to the selected row (the dial rows highlight the front dial).
  The pictures are made on the camera from its own, at no noticeable wait.
- The movie menu's buttons are unchanged.

**The film in the photo** ([#20](https://github.com/androidfanman/caduceus-om3/issues/20))
- **Every JPEG taken on a FILM keeps the film:** its name in the EXIF Image Description (`FILM 9 Velvia 50`), and in
  the User Comment the name and the whole recipe as a short code:
  `Caduceus FILM 9 Velvia 50 om3.1.ERAP____ABAAAPD_MO7xMzNVEP4CANDQABAQAAAAAAA`. Photos on COLOR 1–4 with your own
  settings, CRT, ART or MONO keep the camera's blank fields.
- **Codes keep working across versions:** new settings go into spare room in the code (0 = off), so an older Control
  Panel or site still reads a newer code and a newer one reads an older code. Only a change that can't follow that
  rule gets a new name (`om3.2.`). Spec: [docs/PHOTO_CODE.md](docs/PHOTO_CODE.md).
- **Control Panel:** **Open...** takes a JPEG, and **Paste link** takes a photo's comment or code: the film is added
  to your films with its name.
- **Developer kit** for sites and apps (for example a recipe site where people upload a photo):
  [devkit/photo-code](devkit/photo-code/) and `caduceus-om3-photo-code-kit.zip` with the release: a JavaScript
  reader with no dependencies, the field table, test examples and a demo page. Apache-2.0. A real camera photo with its
  EXIF (FILM 19 Astia 100F) was added to the folder after the release.

**Debug log (optional)**
- Copy `DEBUG.TXT` (an optional download with the release) into `OM3MOD` and the camera writes a plain-text
  `OM3MOD/CADLOG.TXT` at each shutter-button event: the build, which card files loaded and whether each matches the
  firmware (naming any that doesn't), the picture mode and film, the last save result and the last 32 events. For bug
  reports when you're asked for one. Delete `DEBUG.TXT` to turn it off (from the next start): without it the camera
  writes nothing.
- Uses new code space proven on the camera (256 KiB more of section 6).

**Website**
- New guide pages: [Install](https://androidfanman.github.io/caduceus-om3/pages/install/),
  [Using it](https://androidfanman.github.io/caduceus-om3/pages/using/),
  [FAQ](https://androidfanman.github.io/caduceus-om3/pages/faq/),
  [Roadmap](https://androidfanman.github.io/caduceus-om3/pages/roadmap/) (with the GitHub issues) and
  [Changelog](https://androidfanman.github.io/caduceus-om3/pages/changelog/); a shorter README.
- Feature comparison with Caduceus for the E-P7: [docs/PARITY.md](docs/PARITY.md).

**Films**
- Gold 200 and CineStill 800T: their split tone moved to the Highlights wheel, as in the approved designs (Gold 200:
  Orange +1, CineStill 800T: Green-cyan +1); they had been on the Shadows wheel. In the Control Panel and the optional
  `LOOKS.BIN`.

**Card files:** `GUIDES.BIN` is new (always copy it with the firmware). `LABELS.BIN` and `TONES.BIN` are as v0.26.2.

**Control Panel** (same day, after the release)
- **New film sim: Cuban Negative** (Colour negative, film 62): our own design of the warm, sun-baked look of colour
  negative travel photos of Havana; golden light, honeyed skin, deep sun-faded reds, turquoise blues, olive greens and
  soft, lifted shadows. No grain or Glow (add them yourself). It replaces the starter look "Cuban Neg" from Caduceus
  for the E-P7, which had grain and Glow built in; a film you took from that starter look now resets to Cuban
  Negative.

## v0.26.2
Films load at power-on, the dials step through the films, and three fixes. Firmware camera-tested (2026-11-09, build
sd4).

**Firmware**
- **Films load at power-on:** the card files load by themselves a moment after the camera starts; no half-press
  first. Live view and the labels follow as soon as they are loaded. A half-press or OK still loads them too.
  From [fernandezk26](https://github.com/fernandezk26/camera-stuff)'s fork (the loader task); see [research/archive/sdload/README.md](research/archive/sdload/README.md).
- **Super control panel:** the dials on the Picture Mode cell step COLOR 1–4, then FILM 1–20 (and back round); the
  cell and the title follow.
- **Fix: Film Grain with RAW+JPEG froze the camera** after the photo (v0.25 to v0.26.1). A RAW+JPEG photo develops a
  second picture (the RAW's preview), which reset the grain's state while the JPEG was still being made.
- **Fix: "FILM N" on the shooting screen and in the viewfinder** was replaced by "COLOR n" when COLOR n's own
  settings had been changed.
- **Fix: bad bytes in `EDITS.BIN`** (unused bytes saved as 0xFF could make a film's saved changes unreadable): they
  are cleaned when saved and when read. Found and first fixed by [fernandezk26](https://github.com/fernandezk26/camera-stuff).
- `GUIDES.BIN` is new (always copy it with the firmware); `LABELS.BIN`, `TONES.BIN` and the optional `LOOKS.BIN` are
  as v0.26.1.


**Control Panel** (same day, after the release)
- **Look links and files carry their format and minimum firmware:** every look starts with
  `"schema": "caduceus-om3-look/1"` and `"min_fw"` (for example `"0.26"` with split toning, `"0.26.1"` with a WB shift
  past ±5); a set of looks carries the newest of its looks'. The Share window and the message after opening a link
  say which Caduceus version a look needs. `min_fw` is worked out from the settings, never trusted from the file. Old
  links and files open as before.

## v0.26.1
WB shift up to ±7 in films, and the 20 film sims tuned from colour-checker photos. Firmware camera-tested (2026-11-09,
build wb7).

**Firmware**
- `LOOKS.BIN` accepts a WB shift of −7..+7 (record +37 / +38), like the camera's own fine-tune. v0.26 and older
  refused the whole file past ±5, so none of the films loaded.

**Film sims and Control Panel**
- **Control Panel: the editor looks like the camera's Picture Mode screen** (2026-11-09): the HSL wheel with the
  camera's five pages (Color, Hue, Luminance, Shadows, Highlights) drawn as a colour ring with a value outline, the
  Highlight & Shadow box with Sh / Mid / Hi, the WB fine-tune box, and the rows in the camera's order. The wheel, the
  curve's handles and the WB marker can be dragged with the mouse; every slider has − / + ends and stays as well.
- **Control Panel: the 20 film sims tuned** (draft 1, 2026-11-09): new colours, WB and tone for all 20 from the owner's
  colour checker photos, and new split tones on Gold 200, Portra 800, CineStill 800T and Fuji Eterna. Contrast and
  Sharp are as before (Gold 200 now Sharp −1). **New › Reset looks to standard** gives the new set.
- **Control Panel: grain preview** matches the camera better (owner, 2026-11-09: the preview's Med looked like the
  camera's High). High is now drawn as Med was, and Low / Med follow the camera's own steps.
- **Control Panel: WB shift −7..+7**, as on the camera. LOOKS.BIN carries past ±5 only with Export › Firmware on the
  camera › "v0.26.1 or later" (now the default): v0.26 and older refuse the whole file beyond ±5, so for them it is
  saved as ±5 and the export says which looks.
- The release's optional `LOOKS.BIN` is the tuned 20.

## v0.26
Split toning, and a fix for a restart after changing the drive mode. Firmware camera-tested (2026-11-09, build sp4).

**Split toning**
- Two new pages on the HSL wheel, **Shadows** and **Highlights** (INFO after Luminance): each tints the shadows or
  the highlights toward one of the wheel's 12 colours (front dial), with a strength −5..+5 (rear dial; minus = the
  opposite colour). Shown in live view and in the photo; kept per film and over power off (`LOOKS.BIN` / `EDITS.BIN`
  record +53..+56). Hold OK resets it; the `*` shows only when a strength is set.
- New card file `OM3MOD/TONES.BIN`: the guides shown on the two pages (without it the camera's own guide shows).
- How: the look's tint bends the photo's R / G / B tone curves (peak in the shadows or the highlights, each curve
  kept rising), at the end of the tone stage, for photos and live view alike.
- The 20 film sims (optional `LOOKS.BIN`): ten carry a light split tone (strength 1–2); the rest are as in v0.25.

**Fixes**
- Changing the drive mode (for example to silent shooting) and then opening a COLOR or film to change it could
  restart the camera (in v0.25 too): the WB grid row picked up a screen element from the drive-mode screen. It now
  only uses the Picture Mode screen's.

**Control Panel**
- **Split toning** (2026-11-09): two colour wheels, Shadows and Highlights, with the strength, shown in the preview.
  Export › Firmware on the camera now defaults to "v0.26 or later", which saves it; older settings leave it out.
- **Control Panel: OM-3 only** (2026-11-09): the E-P7 side is gone (camera switch, E-P7 packs and `LOOKS.BIN`, look
  codes, export targets). OM-3 looks are shared as links (`op1_` / `ob1_`), as before. The built-in library's starter
  looks from Caduceus for the E-P7 (credited) are still offered on an empty place.

## v0.25
Fast colour film grain, a WB grid row, a Glow row, settings kept over power off, and 20 new film sims. Firmware
camera-tested (2026-11-08, build fx3); the 20 film sims were tuned on the Control Panel's preview.

**Film grain**
- Film Grain on COLOR photos is now made by the camera's **image processor while it develops the photo**, the way the
  Grainy Film Art Filter adds its grain (its ready-made grain texture), but kept in colour. It saves **as fast as a
  photo without grain**, with every other setting (Shading and Glow / Clarity included).
- Three clearly different strengths (Low / Med / High). The texture's slight brightening is taken back, so grain no
  longer lifts the photo, and colours stay as they are.
- The v0.21–v0.24 grain (the camera's Monochrome grain forced on COLOR photos) is gone with its limits: no more black
  and white with Shading, no grain lost with Glow.

**Picture Mode screen**
- **WB row:** one row in place of A-B and G-M. It shows a small grid with the dot where the film's shift is, and
  "A2.G1"-style numbers under WB±. **OK**, left / right or a dial opens the camera's own WB fine-tune screen on the
  film's A-B / G-M, with the camera's own directions.
- **Shading** is back (v0.24.1 hid it), and its number sits in line with the other rows.
- **Glow row:** + is Glow (soft glow), − is Clarity (local contrast), −5..+5.
- **No Art Effects any more:** Star Light, Pin Hole, White Edge and Frame are gone (Shading does the dark corners).
- Picture Mode always opens on its top row.

**Kept over power off**
- Changes to films and to COLOR 1–4 and the film you were on are now kept when you switch the camera off and on
  (a v0.24 bug stopped the half-press save once the editor had been used).
- The viewfinder's info screen shows the film you're on.

**Film sims and the Control Panel**
- **20 new film sims**, our own designs, rewritten with every setting the camera now has (colour per slice, WB shift,
  Contrast, Highlights / Shadows / Midtones, Blacks / Whites, Sharp), in this order as FILM 1–20: Portra 400,
  Gold 200, Kodachrome 64, Portra 800, CineStill 800T, Ektar 100, Ultramax 400, Pro 400H, Velvia 50, Superia 400,
  ColorPlus 200, CineStill 400D, Fuji C200, Ektachrome E100, Reala 100, Provia 100F, Vision3 250D, Fuji Eterna,
  Astia 100F, Agfa Ultra 100. None uses grain, Glow / Clarity or an Art Effect. The release has them as an optional
  `LOOKS.BIN`.
- The Control Panel's list is now **one list, FILM 1–20**, the same order as the camera (no COLOR 1–4 groups). New
  visitors start with the 20 films; **New › Reset looks to standard** gives them to existing users.
- **Film sims** shows **The 20** first, in FILM order; the other films follow under "More". Renamed: Fuji 400H →
  Pro 400H, Superia Reala → Reala 100 (looks using the old names still work); new: Fuji Eterna (the cinema film).
- Export › Firmware on the camera: **v0.25 or later** (new default; Shading kept, Art Effect Off), v0.24.1 (Shading 0),
  v0.22, v0.21, v0.20 or older.

## v0.24.1
v0.24 with the reboot fixed and the Shading row hidden. Camera-tested (2026-11-08). Everything listed under v0.24
below is in this version, except where this section says otherwise.

- **Fixed:** with **Film Grain High**, taking a picture restarted the camera. The grain code no longer asks the
  camera's settings for Shading while the photo is being taken (that call is what restarted it).
- **Shading row hidden** on COLOR 1–4 for now: Shading together with Film Grain turned the photo black and white. A
  Shading value set before flashing stays in effect, so set it to 0 first. Grain with Shading is therefore not added
  the slow way any more (as in v0.22).
- **Control Panel:** Export › Firmware on the camera: **v0.24.1 or later** saves every look with Shading 0; the editor
  warns when a look has Grain together with Shading, and the slow-grain note is only about v0.20–v0.22.
- `releases/v0.24` is removed (it rebooted the camera); v0.24.1 replaces it.

## v0.24 (withdrawn)
Published and withdrawn on 2026-11-08: on the owner's camera, a photo with Film Grain High rebooted the camera.
Replaced by v0.24.1. What it added (all in v0.24.1):

Your films in the camera's Picture Mode list, and the look's settings on the camera's own Picture Mode screen.
v0.23 was never released on its own: its Picture Mode rows are part of this version.

**Films in the Picture Mode list**
- After COLOR 1–4 the list shows every film on the card (`LOOKS.BIN`, up to five per COLOR) as **FILM 1, FILM 2, …**,
  in the same style as the COLOR cells. Choosing one loads it onto the COLOR it belongs to. Its **name** is the big
  title, and the quick menu (super control panel) and the **shooting screen** show **FILM n**.
- **Changes are kept:** whatever you change on a film, or on COLOR 1–4 themselves, stays when you switch away and
  back. The camera keeps them in a new file, `OM3MOD/EDITS.BIN`; the films as built stay untouched in `LOOKS.BIN`.
- **Hold OK** on a film: back to the film as built (on the HSL wheel too). On COLOR 1–4: back to the factory.
- **`*` means changed:** COLOR n from the factory, a film from how it was built; also on each changed row (Blacks,
  Whites, A-B, G-M, Noise Filter … compared with the film).
- The colour wheel row reads **HSL**. Its pages are the camera's own: Color → Color All → Hue → **Luminance** (was
  Light).

**Picture Mode rows (was the Extras page)**
- COLOR 1–4 get the look's settings as rows on the camera's Picture Mode screen: Picture Mode, HSL, Contrast,
  Highlight & Shadow, **Blacks**, **Whites** (−5..+5), **A-B**, **G-M** (WB shift −7..+7), **Sharpness** (Sharp,
  −5 Off..+2), **Noise Filter** (Off / Low / Std / **High**, High is new), **Vignette Correction** (lens correction
  Off / On), Shading and **Film Grain** (Off / Low / Med / High).
- The Film and Extras pages of the wheel are gone (their jobs moved to the list and the rows).

**Switched off for now**
- **Glow / Clarity and Art Effects** are off: with them, grain can only be added the slow way. They stay in your looks
  (and work again on v0.20–v0.22) until fast grain works with them.
- **Grain with Shading** is added the slow way (about 3 s more per photo, no fast burst): the camera's fast grain
  turned such photos black and white. Grain with every other setting is as fast as normal. Faster grain with every
  effect is the next project ([plan](ROADMAP.md)).

**Control Panel**
- Export › Firmware on the camera: **v0.24 or later** (new default; NR High), v0.22, v0.21, v0.20 or older.
- A note in the editor that Glow / Clarity and Art Effects are off on v0.24, and the slow-grain note now also covers
  Shading.

## v0.22
Sharpness as part of the look. Camera-tested.

**Sharp (Extras sector 10)**
- **Sharp −5..+2** per look, in the camera's own sharpness numbers: **0 is its normal**, +1 / +2 crisper, −1 and −2
  as the stock menu's, **−3 and −4 softer than the menu goes**, and **−5 = Off** (no sharpening; the label reads
  "Sharp Off"). It works with Grain and every other Extra. On the camera, Off is clearly softer than 0.
- The camera's own **Sharpness row is gone from the COLOR 1–4 screen** (Contrast is now the last row), so the two
  never overlap. Its stored value is ignored for COLOR photos and no longer counts toward the `*`.
- LOOKS.BIN records keep Sharp in `+52` (BUNDLES slot `+54`). Older firmware rejects a non-zero `+52`.

**Control Panel**
- Sharp replaces the Sharpness slider and moves to the Extras (−5..+2, "Off" at −5). Looks you already have keep
  their sharpness (same numbers).
- Export › Firmware on the camera: **v0.22 or later** (new default), v0.21 (Sharp goes to the camera's Sharpness
  setting, −2..+2), v0.20 or older.
- **Film sims set Sharp:** fine-grained slide and negative films (Velvia, Provia 100F, Ektachrome E100, Kodachrome 25,
  Ektar) a step crisper (+1); portrait, cinema and fast films softer (Portra, 400H, Eterna, Vision3 250D, CineStill
  800T, Superia 800: −1; Superia 1600, LomoChrome 92, Candido 800, Polachrome, FP-100C: −2); Polaroid 600 and SX-70
  softest (−3). None uses Off. Film looks already in your lists get their film's value once, unless you had set
  Sharp yourself; Reset look puts it back too.

## Control Panel updates after v0.21
No firmware change: these work with v0.21 as released.

- **Film sims:** a new button (and "From the film sims…" on an empty number) with 60 film looks, one for each film,
  in five groups: Fujifilm simulations, slide film, colour negative, instant film and cinema print. They're our own
  looks, designed by hand from what each film is known for and tuned on the sample photos, using only the OM-3's
  colour settings (Hue, Light and Saturation per colour, Highlights / Shadows / Midtones, Blacks / Whites, Contrast,
  WB shift). No grain, Glow / Clarity or Art Effects: add those yourself if you like. Preview on your photo, add to
  any empty number, remove like any look.
- The grain preview is gentler, closer to how the photo looks on screen.
- **New sample photos** in OM-3 mode: public-domain (CC0) photos at higher resolution, picked for skin, strong
  colour, greens, blues, night light and sunset, next to the colour-frames photo. The preview is sharp on Retina
  screens and the right size in Safari.
- **Lists:** save all four COLORs' looks as a named list and switch between lists (Save as…, Rename, Delete above
  the looks). The list you're on is the one you edit; the looks you already had are the list "Default". When all 20
  numbers are used, adding a film sim asks first and then lets you pick the look to replace.
- **New standard set** (first visit, and New › Reset looks to standard): one theme per COLOR, all film sims except
  Bleach Bypass, with no grain, Glow or Art Effects. COLOR 1 Fujifilm (Classic Chrome, Classic Neg, Reala Ace, Eterna, Pro Neg Std),
  COLOR 2 slide (Velvia 50, Kodachrome 64, Ektachrome E100, Provia 100F, Astia 100F), COLOR 3 negative (Portra 400,
  Portra 160, Ektar 100, Gold 200, Fuji 400H), COLOR 4 cinema and instant (CineStill 800T, Kodak 2383, Vision3 250D,
  FP-100C, Bleach Bypass). Existing lists are not changed.
- Film sims already in the list you're on are marked in Film sims with where they are ("✓ COLOR 2 · 1"), even after
  renaming or editing them, and **Reset look** on a film sim puts that film's values back.

## v0.21
Film grain on colour photos, looks you save on purpose, and a `*` that means "not factory". Camera-tested.

**Grain (Extras sector 9)**
- **Grain 0 Off, 1 Low, 2 Med, 3 High** on COLOR photos: the camera's own Monochrome grain (same texture, its Low /
  Medium / High strengths), on colour. The label reads "Grain" and the value shows the level.
- On its own, or with NR, the WB shift, Blacks / Whites or VigFix, the grain is made by the camera's image
  processor while it develops the photo: no extra time, and every other setting still applies.
- **With Glow / Clarity or an Art Effect** in the same look, the camera's processor can't add it there, so it is
  added to the finished photo in software (brightness only, the same pattern and strengths). **Each photo then takes
  about 3 seconds longer to save, and fast sequential (burst) shooting isn't possible with that look.** Making this
  fast is on the roadmap.
- Grain shows in the saved photo, not in live view.

**VigFix (Extras sector 8)**
- 0 Camera (your Shading Comp. menu setting) or 1 Off: the lens's vignette correction turned off for photos with this
  look, for natural corners, without changing the menu setting (as Caduceus's VigFix). Labels "Vig Cam" / "Vig Off".

**Saving looks on purpose**
- **Hold OK on the Film page** (a look 1–5 selected) saves the COLOR's current settings into that look. This is now
  the only way a look changes: turn to another look without it and your changes are dropped, so the saved look
  stays as it was. You can try things out without losing a look.
- The Film page never resets, and shows no "Reset" hint.
- **Hold OK on Saturation, Hue, Light or Extras** resets the wheels and Extras as before; the selected look stays.
- **Hold OK on the "COLOR n" item** resets the whole COLOR to the factory settings, Picture Mode settings included,
  and sets the Film page back to 0.

**The `*`**
- The `*` after "COLOR n" now means **something differs from the camera's factory settings** for that COLOR, on every
  page (the Film page included). After a reset, or on Film 0, it's gone; change anything and it's back. A selected
  look usually shows one, since the look changes settings.
- **Film 0** now loads the COLOR's own factory settings. Before, it set everything to 0, which on COLOR 2–4 (whose
  factory saturation and tone aren't 0) left a `*` that wouldn't go away.

**Fixes and smaller changes**
- **WB amber / blue and green / magenta now work with Auto WB.** Before, the WB shift was ignored in Auto WB and only
  applied to the other white balance modes.
- The rear dial stops at each Extras sector's first and last value (before, it could go past the end, and the next
  turns back did nothing).
- A reset could leave a saturation value off its factory setting when the wheel was last on the Film or Extras page
  (COLOR 4 kept a `*` after a reset on "COLOR 4"). The wheel now switches to Saturation for the reset and back
  afterwards.

**Control Panel**
- **Grain** (Off / Low / Med / High) and the **lens vignette correction** in the Extras, both written to `LOOKS.BIN`.
- The preview shows the grain as the photo looks at that size.
- **Drag the line on the photo** to compare before and after (it replaces the "Hold: original" button).
- A note under Grain when a look combines it with Glow / Clarity or an Art Effect: slower saving and no fast burst.
- Looks files keep Grain and the lens correction setting (the lens correction setting was lost on reopening before).
- Export › **Firmware on the camera**: v0.20 or older leaves Grain and the lens correction out of `LOOKS.BIN`
  (older firmware would ignore a file with them set).

**Card files and upgrading**
- Copy `DCOLYMP` (flash it) and both new `OM3MOD` files: `GUIDES.BIN` (the Extras code, made for this firmware) and
  `LABELS.BIN` (adds the VigFix and Grain labels). Keep your `LOOKS.BIN`, `NAMES.BIN` and `BUNDLES.BIN`: looks from
  v0.20 load with Grain off and the lens correction as before.
- Going back to v0.20 or older: those reject a `LOOKS.BIN` with Grain or VigFix set. Save it from the Control Panel
  with **v0.20 or older** chosen in Export.
- `patch.py` accepts the official firmware under the name OM's server uses now, `OLY_E_147_1100_0000_0000.BIN`, as
  well as the earlier `…_3.BIN` (issue #2).

## v0.20
The Color Profile wheel now matches Caduceus for the E-P7: a **Film** page, the colour pages and one **Extras** page
with the look's effects. Camera-tested.

**Pages**
- INFO order: **Film** → Saturation → (All) → **Hue** → **Light** → **Extras** → **Film**. The **Looks** page is now
  called **Film** on the camera (the card file is still `LOOKS.BIN`). The **WB/BW** page is gone: its four values
  moved onto the Extras page.
- **INFO changes page from any slice.** Before, INFO away from 12 o'clock switched to "all colours" instead. The
  editor now reads the camera's own "all colours" state the way the stock INFO does (the camera keeps it in one of two
  settings, depending on the slice it was entered from), so Saturation → All → Hue also works from any slice.

**Extras page** (sector 1 at 12 o'clock, then clockwise)
- **1 NR**: the camera's noise reduction for photos with this look: 0 Camera (your menu setting), 1 Standard, 2 Low,
  3 Off (most texture). It is applied at every photo (the stills Noise Filter reads at capture and in the photo's
  recorded settings) and follows a profile switch; the menu setting itself is never changed.
- **2 Glow ← → Clarity**: −1..−5 glow, the camera's Soft Focus passes on a COLOR photo with Caduceus's five strengths
  (−5 is about the stock Soft Focus); +1..+5 clarity, the same passes with a negative blur weight (an unsharp mask
  with a large radius, as Caduceus). 0 is off.
- **3 WB amber / blue** and **4 WB green / magenta** (−5..+5), added to the camera's own white balance.
- **5 Art Effect**: 1 Star Light, 2 Pin Hole, 4 White Edge, 5 Frame on COLOR photos without an Art Filter (the
  numbers are Caduceus's; 3 does nothing).
- **6 Blacks** and **7 Whites** (−5..+5), the ends of the tone curve.
- **8**: reserved (Caduceus's VigFix is not built for the OM-3 yet).
- **Dial labels:** on Extras, the label next to the value (stock: "Vivid") names the sector and what its value does:
  NR / NR Std / NR Low / NR Off, Glow / Clarity / Glo/Cla, A / B / A/B, G / M / G/M, Art Off / Star / Pin Hole /
  W. Edge / Frame, Blacks, Whites. Other pages keep "Vivid". From the new `OM3MOD/LABELS.BIN`.
- Every Extras value is part of the look: it saves into `LOOKS.BIN` (record bytes +47..+49) and `BUNDLES.BIN`, loads
  with a Film pick, counts for the `*`, and is cleared by the hold-OK reset.

**Live view**
- Glow and the Art Effects now show in live view on COLOR profiles, through the same switch the camera uses for Art
  Filter previews. Clarity shows only in the saved photo (as in Caduceus). Movies recorded with such a look get the
  effect too.

**White frame**
- The Frame Art Effect draws a clean **white** border of the stock size instead of the rough black film edge. The
  firmware's 13 frame pictures are replaced by our own JPEGs (white outside the stock window, nothing copied from OM),
  so this applies everywhere the Frame effect is used, Art Filters included.

**Fixes**
- Hold-OK reset works on the Extras values, and from any page (before, a look whose only change was an Extras value
  looked unchanged, so neither the `*` nor the reset reacted).
- The `*` appears for Extras changes.

**Card files and upgrading**
- New `OM3MOD/GUIDES.BIN` (labels "Extras" and "Film") that also carries the **Extras code**: the firmware had no room
  left, so the effects run from a block of code at the end of this file, loaded and checked at the first half-press.
  The block only runs on the firmware it was built with: always copy the release's `GUIDES.BIN` with its firmware.
  Without it the editor still works and saves the Extras values, but the effects are off.
- New `OM3MOD/LABELS.BIN` (the Extras labels; optional).
- `PROFILES.BIN` is no longer read (v0.19 converted it): coming from v0.16–v0.18, rename it to `LOOKS.BIN`.
- Looks saved by earlier versions load with every Extras value at 0. A test-build card with "Frame" at 1 shows Star
  Light now: set sector 5 to 5.

**Control Panel**
- OM-3 mode has the Extras: **NR** (Camera / Std / Low / Off), **Glow ↔ Clarity** and **Art Effect** (Off, Star Light,
  Pin Hole, White Edge, Frame), saved in `LOOKS.BIN`; the preview shows glow and clarity. Caduceus looks bring their
  NR, glow / clarity and Star Light / Pin Hole along (a halation glow becomes a plain glow; Blur is left out). Text
  says Film and Extras.

**Installer and project**
- `firmware/patch.py` makes v0.20 including the white frames (it draws the 13 pictures itself and patches only those
  bytes of the resource component) and writes `GUIDES.BIN` and `LABELS.BIN` to `OM3MOD`. Older releases build as
  before. `tools/mkpatch.py` makes a release's `patch.json`; `firmware/build.py` builds everything from source,
  byte-identical to the release.

## v0.19
- **Profiles are now Looks**, matching Caduceus: the wheel page is labelled **Looks** (new `GUIDES.BIN`) and the
  bank is `OM3MOD/LOOKS.BIN` (same format). With no `LOOKS.BIN` yet, the camera reads the `PROFILES.BIN` of
  v0.16–v0.18 and the next save writes `LOOKS.BIN`. The Control Panel's OM-3 mode says Looks and exports
  `LOOKS.BIN` (plus a `PROFILES.BIN` button for v0.17–v0.18).

## Control Panel (no new firmware)
- The OM-3 Look Lab is now the **Caduceus Control Panel**, the same tool as Caduceus for the E-P7, with a camera
  switch at the very top: **Olympus PEN E-P7** shows cakelesscoder's panel unchanged, **OM SYSTEM OM-3** the version
  for this firmware (COLOR 1–4 × profiles 1–5, OM-3 ranges, Contrast / Sharpness / Shading, `PROFILES.BIN` +
  `NAMES.BIN` export, Caduceus looks converted). Profiles from the old Look Lab are brought over. Works with v0.17+.

## v0.18
- The Color Profile wheel opens on the **Profiles** page, with the selected profile's name. INFO order unchanged:
  Profiles → Saturation → (All) → Hue → Light → WB/BW → Profiles. Camera-tested.

## v0.17
- **Profile names** under the wheel on the Profiles page ("Velvia", "Empty" …), from `OM3MOD/NAMES.BIN`, drawn by
  the Look Lab in the camera's own label style. Camera-tested.

## v0.16 (test 16 / 16b)
- **Profile bank:** 5 profiles for each of COLOR 1–4 in `OM3MOD/PROFILES.BIN`, each holding every wheel plus
  Contrast, Sharpness, Shading and Shadows/Midtones/Highlights. Profiles page dial 0–5 (0 = neutral); changes made on
  the camera are kept in the selected profile and saved at the half-press. Camera-tested.

## v0.15
- Per-COLOR looks page (wheels only); replaced by the profile bank in v0.16.

## v0.11
- On-camera **Hue**, **Light** and **WB/BW** pages (A/B, G/M, Blacks, Whites) for COLOR 1–4, saved to
  `OM3MOD/BUNDLES.BIN`; page labels from `GUIDES.BIN`. Camera-tested.
