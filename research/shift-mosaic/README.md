# 传感器平移拼接

`stitch.py` 把一组固定机位、横向构图、完整 4∶3 的原始曝光拼成一张图。每张源图的左上角坐标都由画面纹理配准得到。输出只包含实际拍到的区域。

| 模式 | 输入 | 成片 |
| --- | --- | --- |
| `apsc` | 左中右 × 上中下，共 9 张 | 居中截取有连续像素覆盖的 3∶2 矩形 |
| `xpan` | 同一高度的左中右，共 3 张 | 居中截取有连续像素覆盖的 65∶24 矩形 |

在仓库根目录使用装有 [RAW 工具依赖](../../tools/raw_film/requirements.txt) 的 Python。输入可以是全尺寸 ORF、JPEG 或 8 位 RGB PNG。同组统一使用 ORF 或已显影照片，保持相同曝光、白平衡和焦点。对输出坐标而言，第一张是参考原点，其他帧的输入顺序不限。

```powershell
python research/shift-mosaic/stitch.py xpan L.ORF C.ORF R.ORF -o panorama.jpg --report panorama.json
$shots = Get-ChildItem -LiteralPath '.\grid' -Filter '*.ORF' | Sort-Object Name
python research/shift-mosaic/stitch.py apsc $shots.FullName -o extended.tif --report extended.json
```

JPEG、PNG 输出采用 sRGB 显示编码。TIFF 保存线性 sRGB 的 32 位浮点值，适合继续调色，可保留高于 1 的 RAW 高光。ORF 复用仓库已有的全分辨率 RAW 显影。单组 9 张 5184 × 3888 的照片需要约 2.2 GB 临时磁盘空间以缓存线性 RGB。

## 怎样确认真的增加了取景范围

程序先按低分辨率相关峰估计平移，再在原生分辨率上检查分布于重叠区域内的 16 处纹理。图块需要在画面多个区域给出相近的平移值，整组还需覆盖预期的行、列。重复照片、明显旋转或无法匹配的照片会触发错误。拍摄运动中的物体仍可能在成片中出现重影。

JSON 中的 `frames[].measured_xy` 以源图像素表示。对准静止物体，读取最左、最右两帧的 X 差值以及最高、最低两帧的 Y 差值，可以核对实际新增的取景宽高。`output_size` 给出裁去未覆盖边缘后的像素尺寸。

另可使用 `python research/shift-mosaic/telemetry.py 照片.ORF` 读取原始文件内记录的防抖起始位置与当前位置。读取器已在五张 OM‑3 1.1 的普通 ORF 上验证，按标签版本选择可解读的记录。横向两个通道和纵向通道均以机身控制器计数表示。要判断曝光时画面实际移动了多少，应结合上面的光学配准结果。

## 软件验证

```powershell
python -m unittest discover -s research/shift-mosaic -v
```

在原有的固件开发环境中，还可让 MN10300 模拟器执行开发映像中的两段原生代码。测试直接将行规划器生成的内存描述符传给像素合成器，逐字节核对三组缩尺整图，并在 6094 像素全宽下核对两种成片的首行、中行、末行。测试覆盖同一色度对的两个像素分别来自不同帧的接缝。

```sh
node research/shift-mosaic/check-mosaic-pixels.mjs --firmware-build BUILD_DIR
```

实拍纹理试验从台州山景 `P2990489.jpg`（8160 × 6120）中央取出一个 6094 × 4798 区域，在其中截取九个 5184 × 3888 窗口。横、纵相邻窗口各错开 455 像素。以这些窗口作为输入，程序在九宫格和水平三张两种试验中均测得预期的平移值，分别输出 6094 × 4063 与 6094 × 2250。素材来自同一张既有照片，位移在软件中模拟。结果记录在本地 `out-local/shift-mosaic/optical-simulation/simulation.json`。真机的实际位移、边缘成像和多次曝光一致性需要用真实拍摄序列检验。
