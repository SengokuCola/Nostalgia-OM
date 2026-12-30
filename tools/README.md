# 工具入口

## 构建与发布

从仓库根目录运行。发布实现集中在 [release/](release/)，以下命令保留原有参数和路径。

| 任务 | 命令或入口 |
| --- | --- |
| 构建 OM-3 和 E-P1 开发版 | `python3 firmware/build.py --help` |
| 制作 SD 卡 | [make_card.py](make_card.py) |
| 打包 OM-3 并校验重建结果 | `bash tools/release-build.sh vX.Y.Z OUTPUT_DIR`，环境要求见 [发布说明](../releases/README.md#fork-release-builds) |
| 从 OM-3 构建生成补丁 | `python3 tools/mkpatch.py --help` |
| 导出 E-P1 补丁 | `node tools/ep1-release.mjs BUILD_DIR RECIPE_JSON`，校验通过后写入 `spectra/src/data/ep1-patch.json` |

导出 E-P1 补丁前，构建时用 `--version` 指定 [VERSION](../firmware/VERSION) 的第一列（例如 `v0.8.0`）。默认版本含产品名，导出校验只接受纯版本号。用原厂 1.4 和 `--v26-recipe` 构建会生成导出所需的 `base-2.6.bin`。直接用 BODY 2.6 构建时，需将同一底版复制到构建目录并命名为 `base-2.6.bin`。

## 测试与调试

- [双机型模拟器](emulator/dual/README.md) · [固件测试](../tests/) · [测试说明](../research/TESTING.md)
- [AirDrop](../modules/airdrop/) · [RAW 显影](raw_film/README.md) · [A53 性能测试](../modules/film-engine/) · [位移合成](../modules/pixel-shift/)
- [Spectra 离线参考图](../spectra/README.md#spectra-reference) · [应用测试](../spectra/tests/)
