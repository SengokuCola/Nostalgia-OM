# 固件开发普遍性踩坑（内存、启动、RTOS 与状态机）

## 1. 扩展段硬边界与大缓冲区挤爆 `.ext13`

- **踩坑点**：`.ext13`（`0x60fac000..0x6103f000`，上限 **602,112 字节**）和 `.fb_runtime`（`0x6031f000..0x60357000`，上限 **229,376 字节**）都有严格硬件/加载器边界，绝不能仅靠改大 `build.py` 常量绕过。
- **典型表现**：往默认固件里同时塞入多个大 `.space` 环形缓冲（如 `cybercard`、`focus_sweep`、`sunlit`、`physfile`、`is-timing` 的 `it_rows`）时，链接阶段直接触发 `AssertionError` 溢出。
- **应对原则**：
  - 诊断型环形缓冲（如 [focus_sweep.inc](../../firmware/src/focus_sweep.inc) 的 `SW_CAP`、[recorder.inc](../../firmware/experimental/is-timing/recorder.inc) 的 `IT_CAP`）必须严格控容，或按需放到 `.fb_runtime` / 动态内存池（`fb_mm_alloc`）。
  - 不要再用 `.ifndef OM3_IS_TRAVEL_STAGED` 这类互斥宏去粗暴裁掉正式功能，容量紧张时优先压缩诊断缓冲。

## 2. 启动期段加载顺序（`SEC_READY` / `static:section-order`）

- **踩坑点**：OM-3 启动时分阶段加载固件各段。位于 Section 1/2 的 Hook 如果在启动尚未完成时直接跳转/调用 Section 6（`.ext13` 等）或 Section 7 的函数，真机会在冷启动阶段崩溃。
- **定位方法**：运行 `emu_test.py` 时关注 `static:hook-list`、`static:hook-sections`、`static:section-order` 检查；新增 Hook 必须先检查 `SEC_READY` 再进入扩展段逻辑，并同步登记到 `build.py` 的 `HOOKS` 与 [tools/test/hooks.json](../../tools/test/hooks.json)。

## 3. RTOS `fopen(..., "w")` 不截断旧文件

- **踩坑点**：OM-3 的底层 `fopen(..., "w")` **不会把已有文件截断为 0**（见 [editor.s](../../firmware/src/editor.s) 中 `dl3` 注释）。如果这次写出的内容比上次短，文件尾部会残留上次的旧字节。
- **应对原则**：写固定长度文本（如 `CADLOG.TXT` 尾部用空格 `0x20` 填充至 `lg_bend`），或确保写入结构自带长度/校验边界。

## 4. 后台日志任务（`lg_mkw`）与无 `DEBUG.TXT` 时的写卡污染

- **踩坑点**：部分功能（如 CMOS 位移的 `s2_auto_trig_poll`、`s2_dng_flush`）借用了 `lg_wk` 后台任务轮询。如果在未检测到 `OM3MOD/DEBUG.TXT` 时直接跳转到 `.Lstart_card_logger`，会置位 `lg_on=1`，导致每次开机都在用户普通 SD 卡上强行写出 `CADLOG.TXT`（也会让 `debug-log-off-writes-no-log` 回归失败）。
- **应对原则**：无 `DEBUG.TXT` 时，仅当确实需要后台轮询（如 `MF_CFG_SHIFT != 0`）才启动 `lg_mkw`，且**保持 `lg_on = 0`**，绝不触发 `CADLOG.TXT` 落盘。

## 5. 机身设置项还原的先后依赖

- **静音快门 vs 机械单张**：在 [mfmenu.s](../../firmware/src/mfmenu.s) 退出特殊连拍/位移状态时，必须**先还原 Silent 设置（`1222`），再还原机械单张（`3265=0`）**，否则 OM-3 会拒绝接受单张驱动模式切换。
- **位移模式 vs 物理拨盘 COLOR**：开启 `MF_CFG_SHIFT` 时，即使物理创意拨盘处于 `COLOR` 档位，`ex_live` 也必须跳过胶片后处理挂载，避免把物理胶片滤镜叠到多帧原始序列上。
