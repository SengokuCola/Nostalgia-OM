# OM-3 全栈固件与 UI 逆向开发套件（`om3_sdk`）

本目录与 `firmware/om3_sdk/` 将 OM SYSTEM OM-3（固件 1.1 / `E147`）全仓库已验证的 **11 大核心逆向子系统**封装为强类型 Python SDK 与命令行工具，涵盖 Genifa GUI 调色板、LZ4 多语言资源与子集字库、菜单/弹窗布线、双屏 HUD、OSD Type-11 RLE 图标编解码、硬件显示控制器 MMIO 与 `YC422` 合成、按键/拨轮/快门输入与冷启动跳板、1,712 项原厂设置校验器表与门面虚表、15 个固件内存扩展段与汇编安全审计、11 种 `OM3MOD/*.BIN` 容器 CRC-32 校验，以及 MN103E + Cortex-A53 异构双 SoC RPC/ISC 通信与 ISP 管线。

---

## 架构与模块总览（11 模块）

| 模块 | 职责概要 |
| :--- | :--- |
| `firmware/om3_sdk/clut.py` | Genifa 256 色 ARGB CLUT 调色板引擎（130 组调色板校验、色轮保护区、双别名运行时换肤增量表 `ui_pal.inc` 生成） |
| `firmware/om3_sdk/resources.py` | 原厂 `0101` 资源段纯 Python LZ4 解码、18 国语言文案检索与 **构建期 `zh-CN` 子集字库缺字拦截**（仓库内零固件提取数据） |
| `firmware/om3_sdk/menu.py` | 声明式菜单与 `0x42` 选择弹窗构建器（自动生成 `cp_ord`/`cp_labels`/`cp_vals`/`cp_acts`/`mf_ptitles`/`mf_phelps`/`mf_pickers`/`mf_g8`） |
| `firmware/om3_sdk/hud.py` | 取景器更新函数（`0x6122fb93` / `.hook_si` `0x6123043d`）栈槽位、背屏/EVF 标志位、Data Store 蓝牙胶囊与极简 HUD 汇编表生成 |
| `firmware/om3_sdk/store.py` | `M` 设置区持久化槽位（`OM3I` / `OM3M`）、UTF-16LE 汇编编码器及 `st_get` / `MFB` / `SIB` 命名空间冲突静态审计 |
| `firmware/om3_sdk/icons.py` | OSD Type-11 / Type-3 64 位 RLE 图标编解码、4-bit 半字节字模编解码、24 字节 `PictureDesc`（强制 `>= 0xa0000000` 非缓存 DMA 地址）与调色板语义索引 |
| `firmware/om3_sdk/display.py` | 显示控制器双通道 MMIO（`EVF` `0x9bb88000` / `REAR_TFT` `0x9bb90000` 及 `+0x2000` 锁存寄存器）、BT.601 `YC422` 像素编解码、128 MiB `WINMAP` 跨窗切分与 `WidgetBoxMover` 双比例控件布局器 |
| `firmware/om3_sdk/input_gui.py` | 物理按键（`KeyEvent`）、前后拨轮与创意拨杆（`DialEvent`）、快门（`ShutterEvent`）、`LG_GUI` 页面状态码与 `SEC_READY` 分段冷启动安全跳板生成 |
| `firmware/om3_sdk/settings.py` | 原厂 `1,712` 条设置校验器表（`0x6061912c`，直解合法枚举值列表）、`sid -> NVRAM` 属性键表（`0x6062555c`）、56 项设置门面虚表（`0x60e57474`）及全部自定义虚拟 `sid` 命名空间 |
| `firmware/om3_sdk/memory.py` | 15 个扩展段（`.fb_runtime`, `.ext1..13`, `GUIDES.BIN` `16,448 B` 内存池上限）容量预算分析器，以及 MN103E 汇编静态安全与 Hook 漂移审计器 |
| `firmware/om3_sdk/containers_ipc.py` | 全部 `OM3MOD/*.BIN` 容器（`OM3B/OM3P/OM3L/OM3K/OM3T/OM3G/OM3V/OM3S/OM3N/OM3F/OM4H/APHF`）解析与 IEEE CRC-32 校验、Cortex-A53 RPC/ISC + 44 MiB Pool-3 暗房内存映射、RTOS 非 POSIX `OS_FSEEK` 与 ISP 矩阵/Gamma 偏移 |

---

## 1. 命令行工具全集（`devkit/ui-sdk/cli.py`）

设置 `OM3_STOCK` 环境变量指向官方 `OLY_E_147_1100_0000_0000.BIN` 后，可执行全部 12 个子命令：

```bash
# 1) 检查候选中文菜单词条是否存在于 OM-3 精简版 zh-CN 字库中
python3 devkit/ui-sdk/cli.py check-text "显示风格" "曝光+张数" "徕卡界面"

# 2) 在原厂 4,702 条多语言文案中检索现成词条（免占自定义 String ID，天然支持 18 国语言）
python3 devkit/ui-sdk/cli.py find-string --lang zh-CN --exact "标准"

# 3) 生成 UTF-16LE GAS .hword 汇编定义（自动附带缺字校验）
python3 devkit/ui-sdk/cli.py encode-str mf_s_custom "参数显示"

# 4) 扫描并校验 firmware/src/mfmenu.s 全部静态字符串字形
python3 devkit/ui-sdk/cli.py scan-mfmenu

# 5) 列出全部已逆向的取景器 HUD 元素及对应栈槽位 / 偏移
python3 devkit/ui-sdk/cli.py list-hud-fields

# 6) 按需保留任意取景元素，自动生成 4 字节对齐的 MN103E SIMF 遮罩表
python3 devkit/ui-sdk/cli.py hud-table --keep shutter_speed,aperture,iso,white_balance

# 7) 逆向查询任意原厂设置项（支持枚举名或十进制/十六进制 sid）：打印 NVRAM Key、校验器记录与全部合法选项值！
python3 devkit/ui-sdk/cli.py inspect-setting PICTURE_MODE STILL_ASPECT SHADING_COMP 109

# 8) 查看 0x60e57474 设置门面虚表（56 槽 CALLS/rets ABI）及全部自定义虚拟 sid 段
python3 devkit/ui-sdk/cli.py list-facade

# 9) 解析并校验任意 SD 卡 OM3MOD/*.BIN 容器（CRC-32、xblock 重定位块、WBG1 字模等）
python3 devkit/ui-sdk/cli.py inspect-container card/standard/LOOKS.BIN card/standard/CURVES.BIN

# 10) 统计构建产物目录中 15 个固件扩展段的字节占用率与剩余空间预警
python3 devkit/ui-sdk/cli.py space-report /tmp/build-out

# 11) 静态扫描 MN103E 汇编陷阱（裸 call/jmp 0x...、btst 0 掩码误用）并与原厂 main.bin 逐字节核对全部 Hook 点
python3 devkit/ui-sdk/cli.py audit-asm

# 12) 将 RGB 颜色转换为 OM-3 全量程 BT.601 YCbCr 与小端 YC422 u32 像素字
python3 devkit/ui-sdk/cli.py yc422 226,0,26
```

---

## 2. 图形、图标与硬件显示层（`clut` / `icons` / `display`）

### 2.1 OSD Type-11 RLE 图标与 `PictureDesc`（`om3_sdk.icons`）
OM-3 的菜单图标、拨盘角标与曲线底图采用 64 位分组 RLE 流（每个 `u64` 打包 5 个 12-bit 令牌 `(pal_idx << 4) | (run_len - 1)`，行尾自动截断），描述符必须使用 `>= 0xa0000000` 的非缓存物理别名供 OSD DMA 直接读取：

```python
from om3_sdk import PmPaletteIndex, PictureDesc, encode_type11, decode_type11

stream = encode_type11(pixels_70x30, width=70, height=30)
w, h, roundtrip = decode_type11(stream)

# 自动将 0x60xxxxxx 缓存地址提升为 0xa0xxxxxx 非缓存 DMA 地址并校验 4 字节对齐
desc_bytes = PictureDesc(width=70, height=30, size=len(stream), payload_ptr=0x60fa0000).to_bytes()
```

### 2.2 双通道显示控制器与双比例控件布局（`om3_sdk.display`）
- **MMIO 基址**：`DisplayChannel.EVF`（`0x9bb88000`，`+0x2000` 硬件帧锁存镜像）与 `DisplayChannel.REAR_TFT`（`0x9bb90000`）。
- **128 MiB 总线窗口**：通过 `split_bus_window_span(bus_addr, byte_len)` 自动切分跨越 `0x08000000` 边界的 `WINMAP` DMA 缓冲区。
- **双比例控件表**：Genifa 控件表每项占 `16 B`（`800x600` 4:3 与 `900x600` 3:2 两套 `<4h` 矩形），`WidgetBoxMover` 自动执行边界断言与同步位移（已在 `firmware/build.py` 的 `arrange_shooting_readouts` 中启用）。

### 2.3 UI 调色板换肤引擎（`om3_sdk.clut`）
自动校验 `0x61497208 .. 0x614b7608` 全部 130 组 `256 x ARGB8888` 调色板，自动保护 `0x01010101` 透明哨兵、`SCP_PM` 色轮扇区（索引 `20..24, 34..36, 38..42, 86..90, 122..126`，保留索引 `37` 激活格高亮框）与实时取景合焦确认绿框，并导出双别名运行时切换表 `ui_pal.inc`。

---

## 3. 原厂设置库、输入状态机与异构双 SoC（`settings` / `input_gui` / `containers_ipc`）

### 3.1 原厂设置校验器直解（`om3_sdk.settings`）
`StockSettingsInspector` 直接解析 `main.bin` 中 `0x6061912c` 处的 `1,712` 条 20 字节记录与 `0x6062555c` 处的 `sid -> NVRAM Key` 映射表，无需手工反汇编即可读取任意 `sid` 的合法取值集合。

### 3.2 分段冷启动跳板（`om3_sdk.input_gui`）
OM-3 在屏幕翻转闭合冷启动时异步加载 Section 6（`.ext6` / `.ext11..13`）。若在启动早期触发的 Hook 需要跳入 `.ext13`，必须通过 `emit_sec6_trampoline_asm(...)` 在 `.ext1` 生成检测 `SEC_READY (0xa32de58c) & 0x20` 的安全跳板。

### 3.3 异构 Cortex-A53 通信与 RTOS 关键陷阱（`om3_sdk.containers_ipc` & `memory`）
1. **`ISC_ATTACH`（`0x6004cf97`）返回值陷阱**：合法句柄位于 `0x8xxxxxxx`（按有符号 32 位看为负数！），仅 `-7 <= s32(a0) < 0`（`0xfffffff9..0xffffffff`）表示错误，SDK 提供 `is_isc_attach_error(a0)` 精确判定。
2. **`OS_FSEEK`（`0x608d4fb1`）非 POSIX `whence`**：`0 = SEEK_CUR`、`1 = SEEK_END`、`2 = SEEK_SET`（封装于 `OsSeekWhence`），且 `OS_FOPEN(..., "w")` 不会截断已存在的更长 FAT 文件。
3. **MN103E GAS 与 E147 真机红线**（由 `AssemblySafetyAuditor` 自动拦截，并沉淀于运行期汇编 SDK `firmware/src/ui_sdk.inc`）：
   - 严禁手写裸十六进制 `call 0x...` / `jmp 0x...`（GAS 会静默编译为 PC 相对偏移而非绝对地址，必须在 `editor.ld` 声明符号）。
   - 严禁使用 `clr a0..a3`（MN10300 仅支持 `clr d0..d3`，清零地址寄存器必须写 `mov 0, aN`）。
   - 严禁依赖 VSC `CTRL3 (+0x08)` bit 0 判断通道存活（真机 `E147` 写 `0x0C00`/脉冲，bit 0 恒为 0）；统一调用 `sdk_vsc_active_ch` / `fb_vsc_ch_safe`（基于 `DMAEN +0x60` 与 `movbu (EYE_WORD)`），并在通道关断（`d1 == 0`）时纯内存解绑、零 MMIO 写入。
   - `EYE_WORD (0xa32c1c30)` 高字节含 `0x0300`，**必须使用 `movbu (EYE_WORD), d0` 读低字节**（`1=TFT, 2=EVF`）。
   - `btst IMM, reg` 的立即数是**位掩码**而非位序号（测试第 0 位必须写 `btst 1, d0`，写 `btst 0, d0` 永远为 0）。
   - **触屏与暗房模态屏蔽**：所有 Live View 模态界面（自定义超级菜单、胶卷盒、A53 暗房冲洗、位移拼合、手动过片锁）必须同时在 `.hook_fb_touch` 将坐标改写为 `999`（保证 `0x0400001f` 正常应答不卡死）并在 `fb_event` 中通过 `sdk_darkroom_busy` / `sdk_overlay_active` / `sdk_touch_in_range` 吞掉 Task 165 触屏事件（`0x03000070..0x0300007f`），防止触屏快门穿透引发写卡卡死；打包拨盘（`0x1010002` / `0x1010005`）统一经 `sdk_dial_unpack` 解包 `(4, a0)`。
   - `.ext12` 仅余约 `88 B`，新逻辑与数据表一律放入 `.ext13`（可用 `cli.py space-report` 随时监控）。
