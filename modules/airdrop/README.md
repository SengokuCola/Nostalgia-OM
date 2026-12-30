# OM-3 AirDrop

机身入口位于 [airdrop_mn.inc](../../firmware/src/airdrop_mn.inc)。拍摄界面只读取 Wi-Fi 按钮设置。设置页保存选择，点击 Wi-Fi 图标才进入图库。图库始终等待用户选片和确认。

## 发布构建

在仓库根目录运行以下命令。需要已有的 OM-3 构建环境、MN10300 工具链和原厂 1.1 底版。OM3_STOCK 指向本地底版时不下载固件。

~~~sh
bash tools/release-build.sh v0.9.0 /path/to/dist
~~~

发布脚本校验模块和源码，构建机身，验证菜单、控制块和触摸分支，再用安装脚本还原整包并逐项比对。它还验证二次安装会更新模块并保留个人配方。默认使用已固定的 AIRDROP.DAT，不需要把相机文件系统放在 CI 或源码库中。

修改模块后先在 Linux 运行以下命令。OM3_SYSROOT 指向本地提取的 A53 文件系统，含原机运行库。依赖 ARM hard-float GCC 和 binutils、宿主 GCC、OpenSSL 开发头、zlib、QEMU user-static、Python Pillow 与 Noto Sans CJK Regular TTC。字体路径可通过 OM3_CJK_FONT 设置。

~~~sh
OM3_SYSROOT=/path/to/rootfs bash modules/airdrop/build.sh
python3 -B modules/airdrop/verify.py
~~~

构建同时运行宿主和 ARM 测试。通过后一起更新 AIRDROP.DAT 和 manifest.json。请将这两份文件与源码配套提交。verify.py 检查构建输入、包大小、编码、成员、架构及库版本。源码哈希用于检测版本混用，不能代替对发布来源的验证。

## 代码与行为

- src/airdrop_ui.c 管理图库、后台预热、传输进度和退出。src/prefetch.h 处理跨文件预读。
- src/airdrop_net.h 管理发现和上传。src/policy/ 保留动态排表、发送节奏、分段和恢复，src/stats/ 记录连接与传输统计。现有内部编号便于和 D61 日志对照。
- src/identity.c 使用相机已有 OpenSSL，为每次启动无线会话生成临时客户端身份。没有随包分发的客户端私钥。真机接收兼容性需单独确认。
- 首次通告固定为 D61 的 Y 排列，遵守接收端实际排表并保留扩展回退。D60 的单次对照不足以证明 Y 更快。保留按上传表现自适应的节奏选择。无线芯片程序与冻结版逐字节核对，未改主时钟选举。
- 一槽持续 3 秒后提示。两至四槽持续 5 秒，且当前与区间速度都低于 150 KB/s 时提示。恢复后自动隐藏。

## 诊断

~~~sh
python3 -B modules/airdrop/read_log.py /path/to/OM3MOD/ADDIAG.TXT
~~~

D90 是 v0.9 日志格式。沿用 332 字节控制块和 CRC，记录 DONE 或 END、文件数、耗时、吞吐、槽位、补发、提示及退出状态。槽位统计按最近通告估算。各耗时可能重叠，不能直接相加。hint_mask 的低两位分别表示单槽与二至四槽提示已显示。exit_status 的最高位表示退出超时，0 也可能是退出前的检查点。请按 MENU 回到拍摄界面再关机，强制断电仍可能使最新记录丢失。

## 真实安装包测试

将 OM3_KIT 设为 ZIP 绝对路径，OM3_STOCK 设为官方底版路径，运行以下命令。输出在临时目录，完成后清理。

~~~sh
cargo test --locked --manifest-path spectra/src-tauri/Cargo.toml install_release_kit -- --ignored
~~~

发布前在 OM-3 实测 Wi-Fi 按钮两种选择与重启保存、单张和多张接收、拒绝与取消、低速提示、MENU 退出后立即拍摄及日志落盘。再检查原版 Wi-Fi、胶卷盒、暗房、偏移合成、裁切、日期后背、取景器和原有个人设置。只在本地保留历史实验、旧身份材料、整机底版和实机日志。
