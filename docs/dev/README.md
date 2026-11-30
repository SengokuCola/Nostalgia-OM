# 开发者排障与踩坑手册 (`docs/dev`)

本目录只收录**具有普遍性、容易反复踩坑的硬件/系统边界与排障定位入口**，不堆积一次性测试流水账或历史数据记录。

## 遇到问题去哪查

| 问题现象 / 开发领域 | 先看这篇 | 关键源码 / 工具位置 |
|---|---|---|
| 段溢出（`.ext13` / `.fb_runtime`）、开机死机、RTOS 文件写入异常、菜单/按键状态错乱 | [FIRMWARE_PITFALLS.md](FIRMWARE_PITFALLS.md) | [firmware/build.py](../../firmware/build.py)、[editor.s](../../firmware/src/editor.s)、[editor.ld](../../firmware/src/editor.ld) |
| IBIS 偏移不到位、防抖遥测与曝光时序对不上、多帧拼接失败 | [IBIS_AND_SHIFT_PITFALLS.md](IBIS_AND_SHIFT_PITFALLS.md) | [firmware/experimental/is-step/](../../firmware/experimental/is-step)、[research/shift-mosaic/](../../research/shift-mosaic) |
| 物理胶片偏色/高光溢出、TruePic X 矩阵/伽马异常、实拍标定误差大 | [FILM_AND_ISP_PITFALLS.md](FILM_AND_ISP_PITFALLS.md) | [physfile.inc](../../firmware/src/physfile.inc)、[colourmix.inc](../../firmware/src/colourmix.inc)、[tools/raw_film/](../../tools/raw_film) |

## 实机抓日志入口

1. 将 [debug-log/DEBUG.TXT](../../debug-log/DEBUG.TXT) 放到 SD 卡 `OM3MOD/DEBUG.TXT`（内容任意，固件只检查文件是否存在）。
2. 开机操作并半按/释放快门数次，固件后台任务会在松开快门后写出 `OM3MOD/CADLOG.TXT`。
3. 排查完务必删掉卡上的 `DEBUG.TXT`，避免持续写卡。
4. 常用离线解析与回归工具：
   - 固件模拟器全量回归：`python3 tools/test/emu_test.py <BUILD_DIR> --stock <STOCK_BIN> --out <OUT_DIR>`
   - 防抖时序与 ORF 位置匹配：`python tools/test/read_is_timing.py <CADLOG.TXT> [照片1.ORF ...]`
   - 显影链路参数采样：构建时加 `--develop-trace`，在 `CADLOG.TXT` 搜索 `DEVTRACE v1`
   - 偏移多帧拼接与自检：`python research/shift-mosaic/stitch.py ...`、`python research/shift-mosaic/telemetry.py <照片.ORF>`
