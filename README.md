# Nostalgia-OM

**v0.9.0 · OM SYSTEM OM-3 / Olympus PEN E-P1 Alpha**。在 Spectra 选择机型，制作胶卷卡或生成对应固件。

[下载 Releases](https://github.com/SengokuCola/Nostalgia-OM/releases) · [使用指南](docs/USING.md) · [项目目录与文档](docs/README.md) · [问题反馈](https://github.com/SengokuCola/Nostalgia-OM/issues)

## 支持的机型

| 机型 | 底版 | 可用范围 |
| --- | --- | --- |
| OM SYSTEM OM-3 · E147 | 原厂 1.1 | AirDrop 多选传图、81 波段物理暗房、日期后背、位移合成与走片窗胶卷盒。 |
| Olympus PEN E-P1 · E068 | 原厂 1.4 或 BODY 2.6 | Alpha · [Fn 胶卷盒](docs/EP1.md)、简繁中文菜单、左键放大对焦、峰值与斑马纹。支持在[共用 OM3MOD 目录](docs/EP1.md#共用-om3mod-目录)浏览 20 卷，物理卷采用近似转换。 |

两台相机共用 [固件构建入口](firmware/build.py)、[版本号](firmware/VERSION) 和 [双机型模拟器](tools/emulator/dual/README.md)。各自生成对应机型的固件。请勿在 E-P1 上使用 OM-3 固件。

---

## E-P1 安装与选卷

打开 Spectra，选择 **E-P1 → 固件安装**，载入原厂 1.4 或 pen-ep-mods BODY 2.6。保存生成的 ZIP 并解压。输出为 `DCOLYMP/E0689999.BIN`。读卡与拍摄仍待真机验证，请先阅读[安装说明](docs/EP1.md)。

## OM-3 实拍直出成片

![OM SYSTEM OM-3 机内直出实拍样片展示](docs/images/sample-showcase.jpg)

---

## 1. 81 波段物理胶片暗房

![81 波段物理胶片暗房工作流与显影预览图解](docs/images/physical-film-compare.png)

| 对比维度 | 一般胶片模拟 / LUT 滤镜 | Nostalgia-OM 物理胶片暗房 |
| :--- | :--- | :--- |
| **数据起点** | 8-bit 机内 JPG（高光已压缩） | **12-bit 线性 RAW** 直接冲洗 |
| **色彩建模** | 静态色相 / 饱和度偏移 | **81 波段可见光谱**（380–780nm） |
| **影调响应** | 简单 1D/3D 曲线 | **三层乳剂 H&D 曲线 + 层间化学抑制** |
| **高光与颗粒** | 易断层发灰、贴图式噪点 | **红橙防光晕（Halation）+ 有机银盐颗粒** |
| **显影体验** | 无过程，直接出图 | **4:3 实时暗房显影**（负片橙底反相 / 反转片正像浮现） |
| **自定义扩展** | 仅限原厂预设 | **独立 `.PHF` 物理胶卷包**，Spectra 自由定制写卡 |

- **用法**：用 Spectra 将 `.PHF` 物理胶卷包与 `A53BENCH.DAT` 写入 SD 卡 `OM3MOD/` → 打开胶卷盒选择**带彩虹条**的胶卷 → 直接拍摄即可在机内冲洗输出 20MP 胶片成片（含完整 EXIF）。

**OM-3 拍后预览**　负片浮现阶段使用 320×240 动画。光带开始扫过时切换至屏幕原生分辨率，扫过的区域直接显示最终预览的细节。后屏以 800×600 居中显示完整的 4∶3 照片，取景器以 1024×768 显示。请配套更新固件和 `OM3MOD/A53BENCH.DAT`，旧引擎会沿用小图预览。

### OM-3 日期后背

在胶卷盒选中带彩虹条的物理卷，**短按 INFO** 切换日期后背。底部亮起橙色「日期后背开」后，按 OK 确认选卷。开关默认关闭，所有物理卷共用，关机后保留。长按 OK 仍然控制胶卷滤镜。

日期取自拍摄时的机身时钟，按 `'年 月 日`（如 `'26 12 14`）印入暗房 JPEG 右下角，横竖拍自动转向。暗处光晕较浓，高光处会淡出。拍摄前请校准机身日期，已经印上的数字无法通过关闭开关去掉。普通卷、位移合成及 RAW 数据不受影响。

请配套更新 v0.9.0 固件、`OM3MOD/GUIDES.BIN` 和 `OM3MOD/A53BENCH.DAT`。旧版暗房引擎会忽略开关。当前已通过模拟器验证，待真机确认。

---

## 2. CMOS 偏移合成（28.3MP & XPan）

![CMOS 偏移合成模式像场利用图解](docs/images/shift-mode-principle.png)

![CMOS 偏移合成画幅尺寸与信噪比对比](docs/images/shift-mode-comparison.png)

- **用法**：确保 `OM3MOD/S2SHIFT.DAT` 已在卡中 → 机内 **自定义菜单 → 偏移模式** 选择 **四角合成（28.3MP）** 或 **XPan 宽幅拼接** → 握稳按快门即可机内自动合成（切回胶片卷自动退出）。

---

## 3. Spectra 暗房工作台 & 走片窗胶卷盒

![Spectra 暗房工作台界面](docs/images/spectra-darkroom.png)

- **走片窗胶卷盒与自定义 UI** 支持原厂标准界面与「经典黑红」取景界面，覆盖机背屏和 EVF。胶卷盒左侧选卷、右侧实时预览，**长按 OK** 开关滤镜并与菜单双向同步。
- **更多玩法**：裂像手动对焦辅助、走片窗过片锁、Cyber Card 赛博透卡、简体中文扩展菜单。
- **Spectra**：支持浏览器在线使用或从 [Releases](https://github.com/SengokuCola/Nostalgia-OM/releases) 下载 Windows 或 macOS 免安装版（内置暗房调色、`.ORF` 预览与一键固件安装）。

---

## OM-3 隔空投送

在设置菜单的 **Wi-Fi 按钮** 选择 AirDrop 或原版 Wi-Fi。选择 AirDrop 后，点拍摄界面的 Wi-Fi 图标进入图库。用 OK 勾选照片，按 INFO 选择接收设备，在手机上接受。完成后按 MENU，等回到拍摄画面再关机。

接收设备需要打开 Wi-Fi 和蓝牙，并允许隔空投送。可以连着家庭 Wi-Fi 传图。若持续低速，先暂停占网的应用，也可以在控制中心断开当前网络，保持 Wi-Fi 功能开启。速度随手机分配的时隙和无线环境变化。

机身和卡上模块需配套更新。旧版安装器可能漏装 `OM3MOD/AIRDROP.DAT`。故障排查可提供 `OM3MOD/ADDIAG.TXT`，无需拍屏。此功能仍需真机验证。

## 安装（OM-3 原厂 1.1）

1. 从 [Releases](https://github.com/SengokuCola/Nostalgia-OM/releases) 下载对应平台的 Spectra。Windows x64 直接运行 EXE，macOS 解压后打开 Spectra.app，支持 Apple 芯片与 Intel。
2. 先备份 SD 卡。打开 **OM-3 → 固件安装**，使用内置补丁，选择原厂 1.1 固件或允许自动下载。选择 SD 卡根目录直接写卡，或生成到电脑后复制 DCOLYMP 并合并 OM3MOD，保留个人配方。macOS 请手动选择卡根目录。
3. 关机状态下按住 **OK** 开机刷写；指示灯常亮约 5 分钟转闪烁后关机即完成。
4. 妥善保存 `restore/E1479999.BIN` 以便随时恢复原厂固件。

---

## 授权与署名

基于 [androidfanman/caduceus-om3](https://github.com/androidfanman/caduceus-om3)（v0.40.2）与 [cakelesscoder/caduceus-ep7](https://github.com/cakelesscoder/caduceus-ep7) 扩展开发。采用 Apache License 2.0（[LICENSE](LICENSE) · [NOTICE](NOTICE)）。
