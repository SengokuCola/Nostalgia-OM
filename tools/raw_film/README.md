# ORF 胶片色彩显影

从项目根目录运行。此工具以原始分辨率输出 sRGB 的 TIFF、PNG 或 JPEG，直接读取 LookLab 的胶片库及项目的相机标定数据。

```powershell
python -m pip install -r tools/raw_film/requirements.txt
python tools/raw_film/develop.py --list-films
python tools/raw_film/develop.py photo.ORF neutral-16.tiff --film Neutral --metadata neutral.json
python tools/raw_film/develop.py photo.ORF portra.png --film "Portra 400" --metadata portra.json
python tools/raw_film/develop.py photo.ORF tungsten.jpg --film "CineStill 800T" --exposure -0.5 --max-size 1800
python tools/raw_film/develop.py photo.ORF portra-16.tiff --film "Portra 400"
python tools/raw_film/develop.py photo.ORF portra-16.png --film "Portra 400" --bits 16
python tools/raw_film/develop.py photo.ORF cinestill-800t.tiff --film "CineStill 800T" --finish
```

已有 Gold 200 实验参数时，下面的命令会直接从 RAW 模拟底片与印相。[算法、参数拟合与三组实拍验证](GOLD200.md)

```powershell
python tools/raw_film/develop.py photo.ORF gold-print.tif --gold-profile profile.json --metadata gold-print.json
```

该模式沿用相机的拍摄白平衡、传感器黑白电平及色彩矩阵。它在浮点线性 RGB 上应用 `--exposure`，预测底片相对透明片基的红绿蓝光密度，再用参数文件中的印相模型输出 sRGB。界面预设、机内 JPEG 亮度匹配以及 `--shoulder`、`--finish` 只用于常规配方。JSON 报告包括参数文件哈希、传感器校准及饱和估算数据。实验参数的适用相机、训练光照和扫描参考须以该参数的校准说明为准。

`--exposure` 以 EV 调节线性曝光。`--shoulder` 决定从哪个线性 RGB 峰值开始压缩高光，可设为 0 到 1 之间的小数，默认 0.65。明亮的多通道反光对亮度和峰值分别应用肩部曲线，沿原有色相向亮白渐变，单一通道占主导的彩灯保留色彩。未指定胶卷时使用 Neutral，便于对照同一曝光的基础显影。

**同拍机内基础色调**用于标准场景、sRGB 的鲜艳、自然、柔和及人像模式。工具从同一 ORF 提取机内 JPEG，用它的亮度分位数与传感器显影样本估计一条单调曲线，三个颜色通道共用。整幅输出像素来自 RAW。拟合固定使用拍摄白平衡、0 EV 和 0.65 肩部，切换胶卷、`--wb-kelvin` 或曝光仍使用该张照片的同一条基础曲线。应用顺序为线性曝光、配方白平衡及混色，接着高光肩部、sRGB 编码、机内基础曲线，最后是胶片曲线和十二色。相机专有的局部提亮、锐化、降噪及镜头变形校正会造成剩余差异。

带 Caduceus 胶片记录、艺术模式或 i-Enhance 的 ORF 使用标准 RAW 基础色调。内嵌图缺失、过小、裁幅不合或亮度范围太窄时也使用这一基础色调。`--metadata` 报告中的 `camera_tone.source` 标出本次来源，成功校准时同时记录拍摄模式、参考曝光及曲线结点。程序化使用时由 `load_raw` 返回线性数组和元数据，将 `camera_tone=metadata.get("camera_tone")` 传给 `render` 即可应用。

TIFF 默认 16 位，PNG 默认 8 位，两者均可用 `--bits 16` 或 `--bits 8` 指定。16 位输出在浮点显影结束后直接量化，并记录 sRGB 编码。曝光及高光压缩已经写入图像；需要不同的高光映射时可从 ORF 重新显影。

单个通道临近白电平时，显影器使用附近未饱和样本的色比估计它的延伸。第二个通道也临近白电平时，将估计平滑过渡到拍摄白平衡的中性轴，用剩余通道的实测亮度保留天空、反光等区域的层次。三个通道都饱和时只能给出白电平下限，所显示的色彩会受到胶卷白平衡和配方影响。映射到 sRGB 的最后一步沿同一色相压缩接近色域边界的色度。报告的 `channel_levels` 是传感器原始统计，`highlight_estimation` 单独记录估算、完全饱和的 Bayer 单元数。

**RAW 路径**使用 rawpy/LibRaw 解包单张 RGB Bayer 马赛克，采用原始黑白电平和有效裁切区，在浮点相机 RGB 中进行双线性去马赛克。默认按拍摄白平衡显影。固定色温的配方或 `--wb-kelvin` 会使用 OM SYSTEM MakerNote 中的标定增益，在相邻档位之间按倒色温插值，超出标定范围取最近一端。OM-3 的内嵌矩阵将白平衡后的相机 RGB 转入线性 sRGB。元数据 JSON 记录各 CFA 位置的实际峰值、电平和达到白电平的样本占比。峰值到白电平的 EV 距离仅描述这张照片，不代表传感器总动态范围。饱和的感光位置无法由这一步找回原始测量值。

**胶片映射**读取库中配置的白平衡微调、Color Mix、RGB 曲线、分色、反差、高中低调、黑白位及 12 色调整。使用与相机色域调整相同的项目标定，亮度曲线以浮点样条近似固件定点运算。默认输出色彩与阶调，便于逐像素对照。纯特殊效果的 Sunlit Foliage 不列入 CLI 胶卷。

**`--finish`** 依序应用胶卷设置的锐化、颗粒和红晕。锐化使用项目测量的亮度边缘响应。彩色颗粒使用固件 G6 的颗粒图案，按传感器尺寸缩放，并使用固定种子以便重现。红晕按 64 个相机像素为一格统计高光溢出并进行两级模糊，依照机身的明亮画面覆盖率规则淡出。处理过程中底图保持浮点精度。JSON 中的 `spatial_settings` 和 `omitted_spatial_settings` 记录本次选择。

**JPEG 对照**可以将同一场景的中性 JPEG 传入相同命令。它会先读取内嵌 ICC、处理 EXIF 方向，再将显示 RGB 转回线性数值，应用同一套曝光和胶片参数。固定色温在 JPEG 上沿用 LookLab 的 5300 K 日光假设。已带 Caduceus 胶片码的机身 JPEG 会被识别，保留为直出对照。输入、输出和报告请使用不同文件名。
