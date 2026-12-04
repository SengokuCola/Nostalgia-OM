# Nostalgia-OM

**OM SYSTEM OM-3（原厂 1.1）** 开源增强固件：机内 **81 波段物理胶片暗房**、**CMOS 偏移 28.3MP / XPan 拼接**、**走片窗胶卷盒** 与 **LookLab 暗房工作台**。

[下载 Releases](https://github.com/SengokuCola/Nostalgia-OM/releases) · [在线打开 LookLab](https://sengokucola.github.io/Nostalgia-OM/looklab/) · [使用指南](docs/USING.md) · [问题反馈](https://github.com/SengokuCola/Nostalgia-OM/issues)

---

## 实拍直出成片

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
| **自定义扩展** | 仅限原厂预设 | **独立 `.PHF` 物理胶卷包**，LookLab 自由定制写卡 |

- **用法**：用 LookLab 将 `.PHF` 物理胶卷包与 `A53BENCH.DAT` 写入 SD 卡 `OM3MOD/` → 打开胶卷盒选择**带彩虹条**的胶卷 → 直接拍摄即可在机内冲洗输出 20MP 胶片成片（含完整 EXIF）。

---

## 2. CMOS 偏移合成（28.3MP & XPan）

![CMOS 偏移合成模式像场利用图解](docs/images/shift-mode-principle.png)

![CMOS 偏移合成画幅尺寸与信噪比对比](docs/images/shift-mode-comparison.png)

- **用法**：确保 `OM3MOD/S2SHIFT.DAT` 已在卡中 → 机内 **自定义菜单 → 偏移模式** 选择 **四角合成（28.3MP）** 或 **XPan 宽幅拼接** → 握稳按快门即可机内自动合成（切回胶片卷自动退出）。

---

## 3. LookLab 暗房工作台 & 走片窗胶卷盒

![LookLab 暗房工作台界面](docs/images/looklab-darkroom.png)

- **走片窗胶卷盒与双风格自定义 UI**：支持原厂标准界面、「经典红黑」与「拟物胶片机」两套机内实时取景 HUD 与触控控制面板（覆盖机背屏与 EVF）；胶卷盒左侧选卷、右侧实时预览，**长按 OK** 开关滤镜并与菜单双向同步。
- **更多玩法**：裂像手动对焦辅助、走片窗过片锁、Cyber Card 赛博透卡、简体中文扩展菜单。
- **LookLab**：支持浏览器在线使用或从 [Releases](https://github.com/SengokuCola/Nostalgia-OM/releases) 下载 Windows 便携客户端（内置暗房调色、`.ORF` 预览与一键固件安装）。

---

## 安装（OM-3 原厂 1.1）

1. 在 [Releases](https://github.com/SengokuCola/Nostalgia-OM/releases) 下载 `nostalgia-<版本>.zip` 并解压。
2. 生成并写入刷机文件（任选其一）：
   - **Windows 图形安装向导（免 Python）**：同时下载 `LookLab-windows-x64.exe` 打开顶部 **固件安装** 页签，选择解压后的补丁目录即可自动下载/校验原厂 1.1 固件、安全写入 SD 卡（自动保留已有个人配方）并备份恢复固件。
   - **脚本模式（Windows / macOS，需 Python 3）**：运行 `Make SD card files (Windows).bat` 或 `Make SD card files (Mac).command`，再将生成的 `DCOLYMP` 和 `OM3MOD` 复制到 SD 卡根目录（合并 `OM3MOD` 时保留已有个人配方，覆盖更新 `A53BENCH.DAT` 与 `S2SHIFT.DAT`）。
3. 关机状态下按住 **OK** 开机刷写；指示灯常亮约 5 分钟转闪烁后关机即完成。
4. 妥善保存 `restore/E1479999.BIN` 以便随时恢复原厂固件。

---

## 授权与署名

基于 [androidfanman/caduceus-om3](https://github.com/androidfanman/caduceus-om3)（v0.40.2）与 [cakelesscoder/caduceus-ep7](https://github.com/cakelesscoder/caduceus-ep7) 扩展开发。采用 Apache License 2.0（[LICENSE](LICENSE) · [NOTICE](NOTICE)）。
