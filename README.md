# Nostalgia-OM

**Nostalgia-OM** 是面向 **OM SYSTEM OM-3（原厂 1.1 固件）** 的开源固件增强项目，基于原厂 1.1 固件与 Caduceus for OM-3 扩展开发（感谢 androidfanman 与 cakelesscoder 的开源贡献：[OM-3 上游](https://github.com/androidfanman/caduceus-om3) · [PEN E-P7 项目](https://github.com/cakelesscoder/caduceus-ep7)）。

除了经典的走片窗胶卷盒与机内胶片调色，**v0.6.0** 还把真正的 **81 波段物理胶片化学冲洗暗房** 和 **CMOS 四角偏移 28.3MP / XPan 全景拼接** 带进了 OM-3 机身内部，配合 **LookLab 暗房工作台** 一键制作配方、写卡与显影。

[下载 Nostalgia Releases](https://github.com/SengokuCola/Nostalgia-OM/releases) · [在线打开 LookLab](https://sengokucola.github.io/Nostalgia-OM/looklab/) · [使用指南](docs/USING.md) · [报告问题](https://github.com/SengokuCola/Nostalgia-OM/issues)

![LookLab 暗房工作台中，左侧列出胶卷，中间预览 Portra 400 配方下的黄色出租车，右侧显示色调调整面板](docs/images/looklab-darkroom.png)

### 机内直出实拍成片展示

![OM SYSTEM OM-3 机内直出实拍样片展示：81 波段物理胶片暗房、28.3MP 四角偏移合成与 XPan 65:24 宽幅拼接](docs/images/sample-showcase.jpg)

---

## 核心特色与玩法

### 1. 机内 81 波段物理胶片暗房（Physical Film Darkroom）

![传统机内滤镜与 Nostalgia-OM 81 波段物理胶片暗房原理对比](docs/images/physical-film-compare.png)
- **简明原理**：拍摄后不再只套简单的机内滤镜，而是将传感器 12-bit 原始 RAW 直接交给相机内部的 64 位 ARM 协处理器，按真实的 81 波段可见光谱、三层感光乳剂密度曲线（H&D）、层间化学抑制、片基防光晕（Halation）与银盐颗粒模型进行离线冲洗，最终输出保留完整拍摄 EXIF 的 20MP 胶片成片。
- **差异化暗房显影预览**：拍摄后屏幕会以 4:3 无拉伸抗锯齿画面实时呈现冲洗过程——负片（C-41 / ECN-2）从橙色底片逐渐反转显影，反转片（E-6）与拍立得（Instant）则直接呈现正像浮现过程。
- **如何使用**：
  1. 在 [LookLab](https://sengokucola.github.io/Nostalgia-OM/looklab/) 中为喜欢的胶卷导出/写入物理胶卷包（`OM3MOD/P00.PHF` 等）和 `A53BENCH.DAT` 到 SD 卡；
  2. 在相机中打开胶卷盒，**胶卷名称下方带有彩色光谱彩虹条** 的卷即表示已加载物理胶片引擎；
  3. 选中该胶卷正常按快门拍摄，等待几秒显影完成即可在卡上获得物理胶片直出 JPG（保留焦距、光圈、快门、ISO、拍摄时间与镜头型号等完整 EXIF）。

### 2. CMOS 偏移合成：28.3MP 四角高像素 & XPan 宽画幅拼接（Shift Mode）

![CMOS 偏移合成模式原理示意：标准 20MP、四角偏移 28.3MP 与 XPan 真宽幅拼接](docs/images/shift-mode-principle.png)
- **简明原理**：利用 OM-3 机身五轴防抖（IBIS）的精密位移能力，在极短时间内连拍多帧并把 CMOS 传感器平移到四个象限（或横向拼接位置），再由机身 64 位协处理器完成亚像素对齐、接缝融合与色彩还原，在 M4/3 机身上直接合成 **28.3MP 高像素照片** 或 **真·宽画幅 XPan 全景**。
- **如何使用**：
  1. 确保 SD 卡 `OM3MOD/` 目录下已放入发行包自带的 `S2SHIFT.DAT`；
  2. 进入机内 **自定义菜单 → 偏移模式（Shift Mode）**，选择 **四角合成（28.3MP）** 或 **XPan 宽幅拼接**；
  3. 握稳相机（或使用三脚架）按下快门，相机自动完成多帧位移连拍并在后台合成，成片自动保存至 `DCIM` 目录并写入完整 EXIF；
  4. 切回普通胶片卷时会自动退出偏移模式，互不冲突。

### 3. 走片窗胶卷盒（Film Box）与纯净取景
- **左卷右景**：左侧以胶卷罐 + 盒签形式滚动选卷，右侧实时预览完整构图；支持上下键与拨盘快速连按（内置防抖节流，连按切卷顺滑不卡顿）。
- **物理卷彩虹标识**：已配对物理胶片包（`.PHF`）的胶卷，开机首次打开胶卷盒即可在卷名下方看到 16 段光谱彩虹条。
- **长按 OK 一键开关滤镜**：在胶卷盒中长按 **OK** 可临时关闭胶片模拟（左侧胶卷罐同步变为黑白提示），且上下滚动切卷时保持关闭状态，再次长按 **OK** 即可重新开启。
- **开盒预览、关盒纯净**：打开胶卷盒时右侧实时预览当前胶卷色调，关闭胶卷盒后自动恢复原厂中性实时取景且绝不篡改相机自身的白平衡设置。

### 4. 裂像对焦辅助、过片锁与 Cyber Card 赛博透卡
- **手动对焦辅助**：在 MF 辅助菜单中提供复古裂像对焦与合焦微调。
- **走片窗过片锁**：可选开启模拟胶片机“拍一张拨一下过片”的机械仪式感。
- **Cyber Card（赛博透卡）**：支持在实时取景与直出 JPEG 上叠加自定义透明图卡并切换位置。
- **简体中文界面**：覆盖机内扩展菜单、胶片控制页与 LookLab 工作台。

### 5. LookLab 暗房工作台（Web / Windows 客户端）
- 可直接在浏览器访问在线版，或在 [Releases](https://github.com/SengokuCola/Nostalgia-OM/releases) 下载 Windows 安装包（随每次发版自动构建上传）。
- 支持：导入 OM-3 单张 `.ORF` RAW 实时对比显影、为 20 个胶卷槽自定义中文盒签与配方、管理/打包物理胶片 `.PHF` 文件，以及一键同步写入 SD 卡。

---

## 安装方法

支持 **OM SYSTEM OM-3 原厂固件 1.1**。刷机前请确保相机电池电量充足。

1. 在 [Releases](https://github.com/SengokuCola/Nostalgia-OM/releases) 下载最新版 `nostalgia-<版本>.zip` 和 `SHA256SUMS`，校验后解压。
2. 运行 `Make SD card files (Windows).bat` 或 `Make SD card files (Mac).command`（需 Python 3）。脚本会自动从 OM 官方服务器获取原厂 1.1 固件并在本地打补丁（如已有原厂文件，也可运行 `python3 firmware/patch.py --stock 原厂文件路径`）。
3. 将生成的 `DCOLYMP` 和 `OM3MOD` 文件夹复制到 SD 卡根目录（若卡中已有个人配方，合并 `OM3MOD` 时保留你自己的 `LOOKS.BIN` / `CURVES.BIN` / `P*.PHF`，并覆盖更新 `A53BENCH.DAT` 与 `S2SHIFT.DAT`）。
4. 关闭相机，按住 **OK** 键开机开始刷写。指示灯常亮表示写入中（约 5 分钟），待转为闪烁后再关机。
5. 请妥善保存生成的 `restore/E1479999.BIN`。如需恢复原厂 1.1，用它替换 `DCOLYMP/E1479999.BIN` 按相同步骤刷回即可。

[上游安装与故障排查指南](https://androidfanman.github.io/caduceus-om3/pages/install/)

---

## 内置 20 卷默认胶片

可在 LookLab 中自由替换、重排或绑定物理胶片包（`.PHF`）：

| 编号 | 胶卷名称 | 色彩风格 |
| :---: | :--- | :--- |
| 1 | Portra 400 | 温暖柔和对比、自然肤色、通透明亮 |
| 2 | Portra 160 | 细腻低反差、柔和人像肤色 |
| 3 | Portra 800 | 比 Portra 400 更浓郁暖调 |
| 4 | Gold 200 | 暖金黄调、阳光复古感 |
| 5 | ColorPlus 200 | 柔和暖黄、比 Gold 更淡雅 |
| 6 | Ektar 100 | 高饱和明快、浓郁红蓝 |
| 7 | Ektachrome E100 | 干净中性反转片、通透晴空蓝 |
| 8 | Kodachrome 64 | 深红金黄、厚重暗部与沉稳蓝 |
| 9 | CineStill 800T | 电影钨丝灯青冷夜景、暖肤与强红高光 |
| 10 | Velvia 50 | 高饱和风光反转片、深蓝与浓绿 |
| 11 | Provia 100F | 准确反转片色彩、清澈天空 |
| 12 | Pro 400H | 柔和粉彩、通透高光与薄荷青绿 |
| 13 | Pro 160S | 自然人像、柔滑肤色与干净绿 |
| 14 | NPS 160 | 影棚柔和人像、淡雅冷绿 |
| 15 | NHG II 800 | 专业高速负片、自然肤色与深冷蓝 |
| 16 | Superia 400 | 偏青绿调、爽快日常街拍 |
| 17 | Fuji C200 | 清新冷绿与通透蓝调 |
| 18 | Fujifilm 200 | 接近 Gold 但更柔和微暖 |
| 19 | Fujifilm 400 | 暖调明快、鲜亮红金 |
| 20 | Natura 1600 | 干净微冷高速卷、鲜活红与柔和暗部 |

---

## 授权与署名

Nostalgia-OM 由 SengokuCola 基于 androidfanman 的 Caduceus for OM-3 v0.40.2 开发。Caduceus for OM-3 源自 cakelesscoder 的 Caduceus for PEN E-P7。[OM-3 上游](https://github.com/androidfanman/caduceus-om3) · [PEN E-P7 项目](https://github.com/cakelesscoder/caduceus-ep7)

项目采用 Apache License 2.0。[许可证](LICENSE) · [修改与第三方署名](NOTICE)
