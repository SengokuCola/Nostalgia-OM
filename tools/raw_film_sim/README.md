# RAW 物理胶片模拟引擎 (`raw_film_sim`)

基于真实光学与银盐化学过程的模块化 RAW 胶片模拟工具包，采用清晰的 **三阶段物理管线**，并将宽染料无色罩的 **一次成像 / 拍立得** 独立为专属模块。

## 三阶段物理处理流

```text
【阶段一：曝光（纯光学）】  core/stages/stage1_exposure.py
  RGB ─▶ 频谱猜色 (layer_sep / hanatos / usgs) ─▶ Datasheet 感色层吸收 ─▶ 潜影曝光量
                                                                              ▲
                                    ① 乳剂散射 (MTF) ─────────────────────────┤
                                    ② 物理光晕 (FFT 全反射环 / 双高斯) ───────┘

【阶段二：冲洗（化学显影）】 core/stages/stage2_develop.py
  潜影曝光量 ─▶ H&D 密度曲线 + DIR 层间色彩抑制 ─▶ 底片染料密度
                                                      ▲
                                    ③ 显影邻接 (Eberhard) ──┤
                                    ④ 物理颗粒 (Grain) ─────┘

【阶段三：印相（光学转正片）】 core/stages/stage3_print.py
  底片染料密度 ─▶ 放大机透光 (Datasheet 染料曲线) ─▶ 相纸 Datasheet 曝光显影 ─▶ 最终成片 RGB
```

## 目录结构

```text
tools/raw_film_sim/
├── core/
│   ├── stages/
│   │   ├── spectral_inversion.py  # 3 种频谱猜色：物理层分离 (Smits 81段等价) / Hanatos 精密表 / USGS 自然库
│   │   ├── stage1_exposure.py     # 阶段一：测光 + 频谱猜色 + 感色吸收 + MTF 散射 + FFT 全反射光晕
│   │   ├── stage2_develop.py      # 阶段二：H&D 曲线 + DIR 抑制 + Eberhard 邻接 + 染料云团颗粒
│   │   └── stage3_print.py        # 阶段三：底片透射 + 放大机 + 官方相纸 Datasheet 印相
│   ├── pipeline_datasheet.py      # 主力 81 波段官方 Datasheet 引擎 + 33³ Sandwich LUT 烘焙
│   ├── pipeline_instant.py        # 独立方案：一次成像 / 拍立得 (37 波段无色罩宽染料扩散)
│   ├── pipeline_rgb.py            # 轻量对照：RGB 物理管线 v2
│   ├── color.py                   # 色彩空间矩阵、CIE 1931 CMF、普朗克光源、色域软压缩
│   ├── physics.py                 # 测光、MTF/邻接/颗粒算子、3D LUT 查找与 .cube 导出
│   └── raw_io.py                  # RAW + JPG/PNG 统一解码与相机直出图提取
├── profiles/                      # 官方 81 波段柯达/富士胶卷与相纸 Datasheet JSON
├── luts/                          # 烘焙导出的标准 .cube 3D LUT
├── cli.py                         # 统一命令行入口
├── server.py                      # 本地暗房 Web 后端 (http://127.0.0.1:8765)
└── web/index.html                 # 暗房对比体验前端
```

## 命令行示例

```powershell
$PY = "C:\GitHub\caduceus-om3\out-local\raw-film-env\Scripts\python.exe"

# 1. 完整 3 阶段物理显影（可选 layer_sep / hanatos / usgs，光晕可选 fft_tir / gaussian）
& $PY cli.py develop photo.ORF -m datasheet --combo gold_ultra --inversion hanatos --halation-mode fft_tir -o out.jpg

# 2. 独立一次成像 / 拍立得方案
& $PY cli.py develop photo.ORF -m instant -o out_instant.jpg

# 3. 一键烘焙任意组合 + 猜色方案为标准 .cube 3D LUT
& $PY cli.py bake-lut --combo gold_ultra --inversion usgs -o luts/gold_200_usgs.cube
```
