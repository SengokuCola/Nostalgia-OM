# 用实拍负片校准 Gold 200

这个实验接受单张数码 RAW，输出用指定印相方式生成的 sRGB 成片。测量底片时使用三种窄带灯光。模型预测的是这三种光穿过底片时的衰减，分别对应红、绿、蓝三个读数。每种染料会吸收一定范围的波长，因此三项读数都可能受到几种染料的共同影响。

## 一卷胶片提供了什么

DhaliwalX 分别用 Kodak Gold 200 胶卷和 Sony A7C II 手持拍摄了谷仓、向日葵和剑兰。下载包有 15 个 Sony ARW。

| 数量 | 文件夹 | 拍摄的东西 | 在实验中的作用 |
|---:|---|---|---|
| 3 | `digital/` | 三个真实场景 | 模型的输入，与我们平时拍的 ORF 用途相同 |
| 9 | `film-scans/` | 每张已冲洗负片分别用红、绿、蓝灯翻拍 | 测量每个位置在三种灯光下的透光情况 |
| 3 | `clear-base/` | 冲洗过的未曝光胶片，分别在三种灯光下翻拍 | 校正翻拍光源和镜头造成的亮度不均 |

作者另外发布了三幅真实负片的正像，位于原帖每组三图的第三幅，文件名含 `-real`。作者用 Fotufilm 的 Digital Reference / Graded Print 将扫描结果转换为可观看的照片，实验把这三张正像作为一种具体印相风格的目标。数码和胶片的构图、焦点、植被位置及曝光都可能有差别。

[原始数据与摄影说明](https://github.com/DhaliwalX/gold200-dataset) · [ZIP 发布页](https://github.com/DhaliwalX/gold200-dataset/releases/tag/v1.0) · [作者的印相成片](https://discuss.pixls.us/t/fotufilm-an-open-source-film-simulation-engine/60539/32)

## 算法

1. **测量真实底片。** 同一种灯只读取 Sony 传感器上对应颜色的感光位置，扣掉黑电平。用空白片基校正明暗不均，用同帧透明片边确定这次翻拍的亮度基准，避免自动曝光和快门标称值引入偏差。归一化后若有 10% 的光透过，该位置的相对光学密度为 1。若有 1% 透过，则为 2。公式为 `D = -log10(T)`。这里得到三种 LED 下的相对密度。柯达技术资料的 Status M 采用另一套测量条件，数值不能直接对换。[数据集的扫描说明](https://github.com/DhaliwalX/gold200-dataset#scanning-notes) · [柯达 Gold 200 技术资料第 4 页](https://kodakprofessional.com/sites/default/files/wysiwyg/E7022-1.pdf#page=4)
2. **预测虚拟底片。** 从数码 RAW 获得场景线性 RGB，在曝光值翻倍时，这里尚能表达两倍的光。使用一个三乘三矩阵把 RGB 混合成三项有效曝光量，每项随后通过一条单调的饱和曲线。若曝光为 `x`，曲线是 `D = Dmax / (1 + (h/x)^g)`。其中 `h` 控制曲线在多亮的地方达到一半，`g` 控制过渡快慢。用真实底片密度拟合这些参数。曲线的上限是模型参数，三张普通照片不足以测出胶卷在所有条件下的物理极限。
3. **把密度变成可观看的颜色。** 单独的一组矩阵和曲线模拟从负片到正像的过程，先估算每个颜色的印相密度，再用 `10^(-密度)` 换算为反射光，最后才做 sRGB 显示编码。有了独立的印相步骤，可以分别检查底片预测和最终颜色，或更换印相方式。
4. **判定泛化能力。** 每次只用两幅场景校准，余下一幅整张留出。用影像纹理定位手持拍摄的对应区域，同一组测区同时评分旧 Gold 200 和实验版。留出场景的真实照片只用于对齐与评分，不参与拟合曝光、白平衡、曲线或矩阵。结果代表能可靠对齐的纹理区域。被测窗口很多，但独立场景始终只有三个。

模型在现有 RAW 解码和拍摄白平衡之后工作，输入色彩空间为线性 sRGB。相机 RGB 无法唯一确定现场的完整光谱。这里的实测记录只有三个灯光波段，也缺少标准色卡、已知胶片曝光量和成套的包围曝光，因此训练出来的是这一卷、这次冲洗及翻拍条件下的近似。要检验换机身后的效果，最有价值的补拍是同一现场的 OM-3 ORF 与 Gold 200，加入灰卡、色卡和有记录的曝光变化，并固定冲洗及扫描方式。

## 复现和处理自己的 ORF

从仓库根目录运行以下 PowerShell 命令。把发布包保存为 `gold200.zip`，把原帖的三张全尺寸真实底片成片放到 `prints` 目录，并分别命名为 `frame13-real.jpeg`、`frame17-real.jpeg`、`frame18-real.jpeg`。准备命令校验三个原图的 SHA-256。

```powershell
python -m pip install -r tools/raw_film/requirements.txt opencv-python-headless
$study = "out-local/gold200-calibration"
python tools/raw_film/gold_prepare.py gold200.zip prints "$study/inputs"
python tools/raw_film/gold_scan.py gold200.zip $study --positives prints
python tools/raw_film/gold_fit.py --inputs "$study/inputs" --densities $study --out "$study/fit"
python tools/raw_film/develop.py photo.ORF gold-print.tif --gold-profile "$study/fit/profile-study-print.json" --metadata gold-print.json
```

`profile-study-print.json` 用三张真实负片和作者的三张印相成片校准，适合本次本地评测。`profile-scan.json` 使用相同的底片模型，搭配预设的中性印相。要复核某个场景留出的表现，选用对应的 `fold-13.json`、`fold-17.json` 或 `fold-18.json`。例如 `fold-13.json` 的两步参数都未用谷仓拟合。每张照片用拍摄时的白平衡，测试时曝光补偿固定为 0 EV。

原始 ARW 按 [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) 发布。印相 JPEG 的来源及使用条件另见[作者原帖](https://discuss.pixls.us/t/fotufilm-an-open-source-film-simulation-engine/60539/32)和[论坛内容许可](https://discuss.pixls.us/tos#3-user-content-license-3)。使用作者成片的本地对照图均保留署名，本项目的产品包未收录这些照片。

## 实拍结果

数值是各幅可对应测区的典型颜色差异（CIE76 ΔE 中位数，包含明暗和色调，越小越接近作者成片）。最后一列直接输入该场景的真实负片密度，单独检验印相步骤。

| 留出的场景 | 有效测区 | 现有 Gold 200 | 新模型从数码 RAW 开始 | 直接输入实测底片 |
|---|---:|---:|---:|---:|
| 谷仓 | 399 | 8.57 | 20.65 | 4.59 |
| 向日葵 | 97 | 18.08 | 9.86 | 3.74 |
| 剑兰 | 72 | 25.29 | 28.64 | 4.59 |
| 三个场景等权平均 | 568 个测区合计 | 17.31 | 19.72 | 4.31 |

在不知道被测景物的胶片结果时，新模型只有向日葵比现有配方好。一个额外实验用已知的真实底片，替每幅图单独找出最符合其密度的一档曝光补偿。谷仓需要约 −1.11 EV，剑兰需要 +1.56 EV，两者的平均密度误差分别由 0.204 和 0.194 降到 0.057 和 0.061。这个实验使用了被测场景的真实答案，表中正式测试没有这项调节。它表明曝光尺度能解释很大一部分差异，无法从中还原摄影师实际为胶片设置的光圈和快门。

## 下一次实拍怎样区分误差来源

- 让 OM-3 和胶片机在稳定光源下依次拍同一张灰阶和色卡。记下两台相机每次的光圈、快门、镜头和胶片批次，OM-3 固定 ISO、保存 ORF。从不过曝的灰块建立两台相机曝光量之间的换算。
- 固定光源和光圈，胶片机每次只改变一档快门，覆盖暗部、中灰以及亮部逐渐变平的范围。这组照片用来校准模型的三条底片曲线。彩色色块用来检验偏色，另用不同光源重复一组，检查白平衡与机身之间的偏差。
- 每卷保留空白片基，固定冲洗、扫描光源与印相设置。把楼梯、天空、肤色等实际场景留到最后，再比较实测底片与成片两部分的误差。这样可以判断改善来自胶片模拟本身，还是来自调整扫描成片的颜色。
