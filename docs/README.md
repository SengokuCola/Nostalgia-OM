# 项目目录与文档

## 使用相机

| 任务 | 文档 |
| --- | --- |
| 安装与更新 | [OM-3](INSTALL.md) · [E-P1](EP1.md) · [常见问题](FAQ.md) |
| 制作胶卷 | [Spectra](CONTROL_PANEL.md) · [从照片生成风格](PHOTO_TO_LOOK.md) · [照片编码](PHOTO_CODE.md) |
| 拍摄 | [机身操作](USING.md) · [焦点合成](FOCUS_STACKING.md) · [色卡与灯箱](CHART_LIGHTBOX.md) |

## 开发与验证

| 模块 | 源码 | 验证与说明 |
| --- | --- | --- |
| OM-3 | [机身代码](../firmware/src/) · [SDK](../firmware/om3_sdk/) | [模拟器测试](../tests/) · [测试环境](../research/TESTING.md) |
| E-P1 | [机身代码](../firmware/src/ep1/) · [打包逻辑](../firmware/ep1.mjs) | [双机型模拟器](../tools/emulator/dual/README.md) |
| Spectra 离线参考图 | [生成器](../spectra/scripts/physical-reference.ts) · [构建入口](../spectra/scripts/build-reference.mjs) | [跨仓库调用](../spectra/README.md#spectra-reference) · Leica X1 的源码和样片由独立仓库管理 |
| Spectra | [Web 与桌面端](../spectra/README.md) | [应用测试](../spectra/tests/) |
| SD 卡与开发套件 | [卡文件生成](../card/) · [开发套件](../devkit/) | [文件格式](FORMATS.md) · [标准卡数据](../card/standard/) |

OM-3 和 E-P1 共用 [构建入口](../firmware/build.py) 和 [版本号](../firmware/VERSION)。[构建摘要](../firmware/provenance.py) 包含源文件的相对路径。桌面端从本目录读取帮助文档，修改路径时同步检查 [帮助清单](../spectra/desktop/help.mjs)。

## 设计与维护

- [物理胶片引擎](design/PHYSICAL_FILM_ENGINES.md) · [胶片模拟路线图](design/FILM_SIMULATION_ROADMAP.md) · [项目路线图](../ROADMAP.md)
- [开发排障](dev/README.md) · [历版技术记录](DEVELOPER_NOTES.md) · [研究索引](../research/README.md) · [已归档实验](../research/archive/)
- [构建与发布工具](../tools/README.md) · [历史发布包](../releases/README.md) · [调试日志](../debug-log/README.md)

本地输出放在 Git 忽略的 `out-local/`。宣传素材放在 `out-local/media/`，相机备份和恢复文件保留原目录。
