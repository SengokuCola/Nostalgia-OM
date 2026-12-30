# 物理胶片模拟引擎架构与演进记录

本文档记录 OM-3 Spectra 与机身固件中物理胶片模拟引擎的**当前收敛方案**，以及已完成实验并从代码中清理归档的**历史过渡算法**。

---

## 一、当前保留的引擎架构

界面与代码库目前已收敛为 **3 种 Datasheet 彩色负片/电影卷引擎** + **1 种一次成像独立引擎**（见 `spectra/src/physical/types.ts`、`engine.ts`、`hw_isp.ts`）：

### 1. 完整算法（仅供参考）（`full`）

常用入口为「真实」和「快速」。在「更多模式」中可以选择「完整算法（仅供参考）」，默认折叠。
- **实现**：`spectra/src/physical/engine.ts`（`BrowserDatasheetEngine.render`）、`spectral.ts`、`spatial.ts`。
- **管线（全浮点）**：
  1. **阶段一 · 光学曝光**：从 16-bit RAW 线性传感器 RGB（或解码 sRGB）出发，经双锚点自动测光 `computeScannerAutoGain` 与 `exposureEv` 补偿；按 `layer_sep`（Smits 81 段预积分 3×3）、`usgs`（10 材质自然光谱伪逆预积分 3×3）或 `hanatos`（12³ Sigmoid 多项式 → 17³ 曝光 LUT）计算相对曝光 `relExp`；在曝光空间施加三层乳剂双高斯 MTF（`applyEmulsionMtf`）与 260px 物理漫反射 + 菲涅耳全反射环光晕（`applyExposureHalation`）。
  2. **阶段二 · 化学冲洗**：逐像素 `log10(relExp)` 二分插值查官方 Datasheet H-D 密度曲线，叠加对称 DIR 层间抑制矩阵（对角 $1 + 0.22\cdot\text{dirScale}$，非对角 $-0.11\cdot\text{dirScale}$）；在底片 CMY 密度空间施加全分辨率双尺度 Eberhard 邻接效应（`applyDeveloperAdjacency`）与逐像素 RNG + 三通道全图高斯模糊染色云颗粒（`applyDyeCloudGrain`）。
  3. **阶段三 · 光学印相**：以 3200K 放大机光源穿透底片片基与染料密度，经 81 波段官方相纸灵敏度、相纸 H-D 曲线、D50 × CIE 1931 CMF、Bradford D50→D65、白点归一化与软色域压缩预烘焙为 33³ 浮点相纸印相 LUT（`getStage3PrintLut`），按底片密度三线性插值出图。

### 2. 真实（`real`）

Spectra 默认以全分辨率进行软件显影。入口为 `renderReal`。曝光、乳剂柔化、光晕和邻接效应分阶段合并计算，H-D 曲线使用 4096 项查表，印相使用 33³ 相纸表和四面体插值。三通道颗粒复用 128 × 128 的纹理。

真实模式与完整算法使用相同的胶卷参数，输出有数值差异。比较影调和颜色时，建议先同时关闭颗粒，固定曝光和白平衡。开启颗粒后，还需要单独比较颗粒的强度和分布。

### 3. 快速（`fast`）

入口为 `renderFast`。宽、高各减半后计算主要物理过程，再融合全分辨率亮度细节与三通道颗粒。输出尺寸保持不变。

### 4. 一次成像（`instant`）

- **实现**：`spectra/src/physical/engine.ts`（`renderInstantFilm`）。
- 独立于上述三种 Datasheet 引擎，采用宽带无色罩染料串色与扩散受像层模型，还原奶油粉彩与轻雾抬升暗部，并可选植物/紫花光谱补光（`instantSemantic`）。

---

## OM-3 机身硬件管线

以下为机身硬件加速的历史实现。Spectra 的真实和快速模式均可在电脑上独立运行。

- **实现**：`spectra/src/physical/hw_isp.ts`（烘焙 `bakeHardwareIspBundle` + 预览 `renderHardwareIspPreview`）、`physbin.ts`、`firmware/src/physfile.inc`、`colourmix.inc`、`hilat_trial.inc`。
- **目标**：零 3D LUT、全包 20,416 B 100% 驻留 OM-3 MN10300 L1/L2 缓存、无量化色带。
- **离线烘焙（`OM3MOD/P{00..19}.Y33`，magic `"OM4H"`，20,416 B）**：
  - `+0..63`（64 B 头）：Q8 硬件 3×3 矩阵 `hw_mat[9]`（配合 `colourmix.inc` 的 `>>2` = -2 EV 余量，等效增益 `EFF_HW_GAIN = 0.35675`，线性动态范围 `[0..2.803]`）、`grain_q10`、magic `"OM4H"`、线性诊断系数、中性灰 `(cb0, cr0)` 与空间参数（`ebEdge`, `ebMacro`, `halStr`, `halThr`, `halCr`, `halCb`）。
  - `+64..1983`（1,920 B）：3 × (256 主节点 + 64 暗部细节点) u16 12-bit 纯线性正片 Gamma 表，经 2 轮 `precomp` 迭代完成中性灰预补偿，直接写入 TruePic X 硬件 Gamma 表（机身 0 ms CPU）。
  - `+1984..18367`（16,384 B）：64×64×4 B（128×64 4:2:2 `[gY0, gCb, gCr, gY1]`）各向同性 C/M/Y 染料颗粒瓦片，按 `full` 模式在 96×96 中灰图上实测的 `(stdY, stdCb, stdCr)` 标定。
  - `+18368..20415`（2,048 B）：在 11³ 色彩网格上用岭回归拟合的 6 基非线性 1D 可分离色度耦合表 `cb_tab[256]` + `cr_tab[256]`（基函数 `[dcb, dcb², |dcb|·dcb, dcr, dcr², |dcr|·dcr]`，每项 4 B 存 `int8` 增量 `(ΔY, ΔCb, ΔCr, 0)`）。
- **机身两阶段执行**：
  - **Stage 1（TruePic X 硬件）**：线性 RGB × `hw_mat` × `EFF_HW_GAIN` → 12-bit 正片 Gamma → 输出 YCbYCr 4:2:2。
  - **Stage 2（`phys_run` 纯整数后处理）**：抽样构建 128×96 网格，分别做 2 遍 `[1,2,1]/4` 模糊（光晕）与 1 遍/5 遍加权模糊（Eberhard）；随后按像素对单遍查 `cb_tab[cb] + cr_tab[cr]`、叠加光晕与 Eberhard、按 5 级钟形亮度移位表 `ENV_SHIFT[y0]` 叠加颗粒瓦片。

## 二、已移除的历史过渡算法归档

以下三种实验性算法曾在研发过程中用于探索浏览器加速与 OM-3 机身移植路径，现已被 `real`（浏览器端）和 `om3_h8`（机身端）全面替代，相关运行代码与 `P{00..19}A/B.LUT` 生成逻辑已从代码库清理，仅保留设计记录供后续参考。

### 1. `log_fast` — 双 17³ Log 四面体精修版（已移除）
- **核心思路**：
  - 利用 $\log_2(v + 0.004)$ 将 `[0..12.0]` 线性 HDR 曝光压缩到 8-bit `0..255`，避免 sRGB 截断高光。
  - 将完整三阶段拆成两张 17³ `uint8` 3D LUT（每张 $17^3 \times 3 = 14{,}739\text{ B}$，刻意控制在 OM-3 单次 16,448 B `malloc` 上限以内），以纯整数四面体插值（`>>4`）执行：
    - **LUT A（`PxxA.LUT`）**：Log RGB → 底片 CMY 密度 `u8`（`[0..3.2]`）。
    - **LUT B（`PxxB.LUT`）**：底片 CMY 密度 `u8` → 印相 sRGB `u8`。
  - 在 LUT A 前做浮点 `applyEmulsionMtf` + `applyExposureHalation`，在 LUT A 与 LUT B 之间解码回浮点密度执行 `applyDeveloperAdjacency` + `applyDyeCloudGrain`。
- **淘汰原因**：
  - 17³ 网格步距较粗，高饱和/暗部存在明显插值误差与轻微色阶断层；且需维护两张 3D LUT 与多次浮点/定点往返转换。
  - 在浏览器端，`real` 用 1D 伪浮点 H-D 表 + 单张 33³ 相纸 LUT；在机身端，被无需 3D LUT 的 `om3_h8` 取代。

### 2. `dual17_int` — 双 17³ 纯整数三明治极速版（已移除）
- **核心思路**：
  - 沿用 `log_fast` 的双 17³ 架构（LUT A + LUT B），但把前后两个空间算子彻底改写为 100% 纯整数定点实现，模拟嵌入式 CPU 无 FPU 执行环境：
    - **Stage 1（光学）**：在 1/8 分辨率网格上用 2D 整数盒滤波（`boxBlur2DInt`）做内/外双层红光晕并按 `(256 - v)` 自然衰减叠加回 Log 空间；再用纯整数 2D 三层 MTF（红 `[1,2,1]H × [3,1]V`，绿 `[1,6,1]H × [3,1]V`，蓝保持最锐）做乳剂散射。
    - **Stage 2**：整数 `>>4` 四面体查表 LUT A → 8-bit 底片密度。
    - **Stage 3（化学）**：1/8 分辨率 2D 盒滤波宏观密度 + 水平 5 像素微反差构成纯整数 Eberhard；再用 LCG 构造 2D 钟形共享基底 + 独立通道噪声，查 256 项 `envLut` 在 8-bit 密度域叠加颗粒。
    - **Stage 4**：整数 `>>4` 四面体查表 LUT B → 输出 sRGB。
- **淘汰原因**：
  - 机身实测中，MN10300 对 20MP 图像做两轮 3D 四面体查表 + 多次中间缓冲读写仍过于耗时，且 17³ 定点量化易在平滑天空出现色带；转向 TruePic X 硬件 3×3 + 12-bit Gamma + 1D 色度耦合的 `om3_h8` 后彻底废弃。

### 3. `ycc33_fast` — 方案 A：机内 33³ 紧缩色度 YCbCr + Mini-Log + Taylor 颗粒（已移除）
- **核心思路**：
  - 针对机身原生 YCbYCr 4:2:2 后处理缓冲设计单 LUT 方案：
    - **硬件 Mini-Log（`hwLogEncode` / `hwLogDecode`）**：线性 `[0..0.5]` 保持精确 sRGB，线性 `[0.5..4.0]`（+4.5 EV 高光）平滑对数压缩到 `[0.735..1.0]`，使 8-bit YCbYCr 保留 RAW 高光宽容度。
    - **行缓冲整数空间层**：在 4:2:2 行扫描中执行 2D MTF、1/8 网格双层保核红光晕（高亮度灯芯保持奶油白、边缘出红晕）以及高光保护双尺度 Eberhard。
    - **单张 33³ 紧缩色度 YCbCr 4 字节 LUT（143,748 B）**：Cb/Cr 聚焦到有效区间 `[64..192]` 提升色度分辨率；每格 4 字节 `[Y', Cb', Cr', TaylorGrainGain]`，其中第 4 字节预烘焙 Taylor 印相前颗粒增益 $|\partial Y'/\partial Y_{\text{in}}| \cdot \sqrt{D(1 - 0.5D)} \cdot \text{hiTaper}$，以纯整数四面体插值单遍出图并调制 2D 钟形颗粒。
- **淘汰原因**：
  - 143.7 KB 的 33³ 3D LUT 远超 OM-3 CPU L1/L2 缓存与 16 KB 单块堆上限，机身随机访存触发大量 DDR cache miss；最终被总大小仅 20,416 B、100% 命中缓存且零 3D LUT 的 `om3_h8` 替代。

### 4. 旧版 SD 卡导出文件与配置兼容说明
- **`OM3MOD/P{00..19}A.LUT` / `P{00..19}B.LUT` 与 `.om3lut` 导出**：已停止生成。当前 SD 卡导出仅输出 `OM3MOD/PHYS.BIN`（1,312 B）与每卷物理胶卷对应的 `OM3MOD/P{00..19}.Y33`（20,416 B，`OM4H`），与固件 `firmware/src/physfile.inc` 的实际加载逻辑完全一致。
- **`PHYS.BIN` v1 二进制兼容性**：保留原有 1,312 B 结构与字段偏移（`+0` `looks_crc32`、`+4` `active`、`+6` `compute_mode`、`+8` `flags`、`+40` `y33_crc32`），原 `+32..39` 的 `lut_a_crc32`/`lut_b_crc32` 保留为 0；`compute_mode` 编码为 `0 = real`、`1 = full`、`2 = instant`、`3 = fast`。
- **旧版 JSON 和本地存储**由 `parsePhysicalParams` 在读入时迁移。新配置统一写入 `real`、`fast` 或 `full`，机身文件保持原有数字编号。
