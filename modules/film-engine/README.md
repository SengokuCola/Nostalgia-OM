# OM-3 拍后物理胶片引擎

`a53raw64.c` 的默认构建使用双核 Cortex-A53 和 NEON。输入为 12 位 Bayer 数据和 PHF 胶片包，输出为 5184×3888 的 Q92 JPEG、缩略图和暗房预览。机身实时取景的 Y33 文件走另一条路径。

## 构建

在仓库根目录使用 Linux 或 WSL，安装 AArch64 交叉 GCC、AArch64 和 armhf 的 binutils、Python 3、NumPy 及 QEMU user。像素基准使用 GCC 11.4 的 `-mcpu=cortex-a53` 构建。若需要重新编译 32 位的 `a53send`，还需要 armhf GCC 及原有的 `/tmp/om3_rfs`。该目录缺失时构建脚本会校验并复用现有的 `a53send.elf`。

```sh
python3 modules/film-engine/build_a53raw64.py
cp modules/film-engine/A53BENCH.DAT spectra/public/
npm --prefix spectra run build
python3 tests/a53_film.py
```

脚本检查静态 ELF、压缩包回读和固件 96 KiB 上限。默认回归测试会检查三份 DAT 及包内两个 ELF，并在临时目录编译带 `A53_TEST_PIXELS` 的测试版。测试版会另外输出每个 MCU 行的 Y、Cb、Cr 平面以及 PRV2，供 JPEG 量化前逐字节校验。它还会重新计算成品 JPEG 的字节和。测试版仅用于本机验证。

预览测试覆盖两块面板、双核交界行、所有可能的整数平均值和 11 步光带的每个像素。下面两次运行分别覆盖普通 C 和 AArch64 NEON。

```sh
cc -std=c11 -O2 tests/panel_preview.c -o /tmp/panel && /tmp/panel
aarch64-linux-gnu-gcc -std=c11 -O2 -mcpu=cortex-a53 -static tests/panel_preview.c -o /tmp/panel-arm
qemu-aarch64-static -cpu cortex-a53 /tmp/panel-arm
cc -std=c11 -O2 tests/date_back.c -o /tmp/date-back && /tmp/date-back
```

## 复测速度和画质

先保留改动前**从源码构建**的 `a53raw64.elf`。预先存在的 DAT 可能早于本地源码。将四张 ORF 样片放在 `spectra/public/samples/raw/`，使用装有 rawpy 和 NumPy 的 Python 打包一次。

```sh
python3 tests/a53_film.py --pack /tmp/packed
python3 tests/a53_film.py --samples /tmp/packed --baseline /tmp/before.elf --repeat 5
```

每轮交换新旧程序的运行顺序，检查 JPEG 的全部字节。对每张照片分别取新旧耗时中位数，再用旧版中位数之和除以新版中位数之和。速度提高 300% 对应 4 倍吞吐量，即耗时降到原来的 25%。

有旧版像素散列清单时，可另加 `--matrix reference.json --jobs 4`，逐一检查样片与 `card/standard/P*.PHF` 的所有组合。清单的 `raw` 和 `film` 将不含扩展名的文件名映射到 SHA-256，`results` 每项记录 `case`（如 `P2991956-P03`）、`yuv` 和 `jpeg`。并发只用于一致性验证。正式计时始终串行启动每个双核程序。

## 全按快门到可以拍下一张

需要同时使用支持计时的 OM-3 补丁固件、同一次构建的 `GUIDES.BIN` 和 v5 `A53BENCH.DAT`。只换 DAT 无法读到快门事件。老固件不请求计时，v5 会保留原来的 JPEG 布局。

物理胶片额外生成的 JPEG 会在 EXIF 的 `UserComment`（0x9286）中记录秒数。例如 `OM3 Film development (S2-ready) 6.123004 s` 表示 6 秒 123004 微秒。胶卷代号继续保留在 `ImageDescription` 和 `Software` 中，分别最多 14 和 11 个字符。机身原厂 JPEG 和 ORF 保持原样。

从固件收到全按快门（S2）的事件开始，到暗房释放缓冲区、重新允许下一张物理胶片拍摄为止。包括曝光、传输、显影、写卡、显影动画和成片停留。不计半按等待、下一次对焦或用户手动过片。计时范围限于固件控制的拍摄锁，无法判断闪光灯回电等独立限制。计数器每 2147.483648 秒循环一次，适用于短于该周期的拍摄。小数位表示记录单位，实际精度须用真机核实。

JPEG 先保存，解除拍摄锁后后台任务再写计时。写入前核对文件长度、预留内容和该次 S2 的计数器值。只有拍摄流程完整、收到引擎确认且三项核对均通过，才会改动第二扇区内的 32 个字节。这个扇区没有图像、缩略图或目录数据。缺少 S2 不推算时间。未完成补写时，照片可能显示 `n/a` 或不含该字段。若 JPEG 空间不足以增加 584 字节，优先保留原图和缩略图，时间仍可从日志查看。

使用已配置的 om-emu、QEMU 和 Pillow 验证按键、倒计数器回绕、连续快门以及模拟卡上的 EXIF 回写。下面的测试用 QEMU 的 JPEG 代替模拟器缺少的传感器到 A53 环节，时间只用于核对字段。

```sh
python3 tests/a53_timing.py "$BUILD" --raw /tmp/packed/P2991956.bin --out /tmp/om3-time-check
```

## 读取机身日志

在配套固件的 `OM3MOD/A53BENCH.TXT` 中比较同胶片、同参数、同场景的多次拍摄。每次切换 DAT 后先从日志确认是否加载预期版本。首次执行会解包，后续拍摄会复用已解包的程序，两类耗时分开统计。

| 字段 | 统计范围 |
|---|---|
| `S2_TO_READY_US` | 全按到物理胶片再次就绪的总微秒数，缺少对应全按事件时记为 `n/a` |
| `S2_EXIF_OK` | 1 表示计时字段写入并成功关闭文件，0 表示未写入或无法确认成功 |
| `A53_PLANB_ALL_US` | 固件等待 A53 命令完成的时间，单位为微秒。包含首次执行时的解包、显影和报告发送，两版均可对比 |
| `PASS1_PYRAMIDS` | 白平衡、曝光、高光、胶片模糊、光晕和邻接效应的预计算 |
| `PASS2_20MP_2C` | 双核逐条带显影及编码。方括号内各段是两个工作线程的平均耗时 |
| `TOTAL_END2END` | 保留 v3 口径，累计初始化、两轮计算及 JPEG 输出整理 |
| `pub` | 发布机身预览，包括所请求的面板、光带帧及缓存清理 |
| `wall` | 从引擎初始化到 JPEG 整理完毕的实际经过时间，包含预览发布和缩略图生成 |
| `SD_JPG_WRITE_US` | 机身另行记录的写卡时间，单位为微秒 |

QEMU 的 `rawfile` 运行不含机身面板发布、传感器取数、引擎传输、启动及存储卡写入。模拟器耗时和 ARM 指令计数只能用于各自的对照，机身速度需要用相机日志确认。
