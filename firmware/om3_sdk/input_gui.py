"""Physical Key / Dial / Touch / Shutter Event Codes, GUI States & Cold-Boot Safe Trampolines.

Consolidates OM-3 v1.1 input routing (`.hook_fb_key = 0x610b9fdb`, `.hook_fb_touch = 0x611998f1`),
GUI state machine IDs (`LG_GUI = 0x62ce5864`), hardware mode switches (`UI_PSW`, `UI_DIAL`),
staged loader readiness masks (`SEC_READY = 0xa32de58c`), and MN103E trampoline generation.
"""
from __future__ import annotations
from enum import IntEnum


class KeyEvent(IntEnum):
    """UI event codes delivered to `.hook_fb_key` (`0x610b9fdb`, Task 165).
    Shutter, arrow & OK codes follow `{+0: press, +1: release, +2: repeat, +3: long}`."""
    S1_PRESS       = 0x1000000
    S1_RELEASE     = 0x1000001
    S1_HOLD        = 0x1000002
    S1_LONG        = 0x1000003
    S2_PRESS       = 0x1000004
    S2_RELEASE     = 0x1000005
    S2_HOLD        = 0x1000006
    S2_LONG        = 0x1000007
    UP_PRESS       = 0x100000A
    UP_RELEASE     = 0x100000B
    DOWN_PRESS     = 0x100000E
    DOWN_RELEASE   = 0x100000F
    LEFT_PRESS     = 0x1000012
    LEFT_RELEASE   = 0x1000013
    RIGHT_PRESS    = 0x1000016
    RIGHT_RELEASE  = 0x1000017
    OK_PRESS       = 0x100001A
    OK_RELEASE     = 0x100001B
    OK_HOLD        = 0x100001C
    OK_LONG        = 0x100001D
    MENU_PRESS     = 0x100001E
    MENU_RELEASE   = 0x100001F
    MENU_HOLD      = 0x1000020
    PLAY_PRESS     = 0x1000022
    PLAY_RELEASE   = 0x1000023
    DELETE_PRESS   = 0x1000026
    DELETE_RELEASE = 0x1000027
    INFO_PRESS     = 0x100002E
    INFO_RELEASE   = 0x100002F
    AF_ON_PRESS    = 0x1000032
    AF_ON_RELEASE  = 0x1000033


class DialEvent(IntEnum):
    """Rotary encoder & front Creative Switch event codes.
    NOTE: BOTH `0x1010002` and `0x1010005` can carry grouped reports whose actual physical
    encoder ID (`0x1010002` rear / `0x1010003` front) is in `*(u32*)(4, a0)` — always unpack!"""
    REAR_DIAL      = 0x1010002   # May also be grouped; check *(u32*)(4, a0) in {0x1010002, 0x1010003}
    FRONT_DIAL     = 0x1010003   # Pass d0=0x1010003 to fb_dial_delta (0x61084332)
    GROUPED_REPORT = 0x1010005   # Physical encoder ID sits in *(u32*)(4, a0)
    CREATIVE_TURN  = 0x1010007   # Front COLOR / MONO / ART / CRT switch rotation
    CREATIVE_MSG   = 0x0900004D


class TouchEvent(IntEnum):
    """Task 165 touch events delivered to `.hook_fb_key` (`dl_walk`) AFTER GUI replies `0x0400001f`.
    Swallowing `0x03000070..0x0300007F` in `fb_event` blocks Live View Touch Shutter & Touch AF."""
    RANGE_MIN      = 0x03000070
    TOUCH          = 0x03000072
    LONG           = 0x03000073
    RELEASE        = 0x03000074
    TAP            = 0x03000075
    SLIDE          = 0x03000076
    DOUBLE_TAP     = 0x03000077
    FLICK          = 0x03000078
    RANGE_MAX      = 0x0300007F


class GuiTouchKind(IntEnum):
    """GUI touch report `(8, a2)` kind delivered to `.hook_fb_touch` (`0x611998f1`, msg ID `109`).
    To neutralize a Live View GUI touch without hanging the touch reply (`0x0400001f`),
    rewrite `(12, a2)` and `(16, a2)` to `GUI_TOUCH_OFFSCREEN_XY` (`999`) before jumping to stock."""
    TOUCH          = 1
    LONG           = 2
    RELEASE        = 3
    TAP            = 4
    DOUBLE_TAP     = 5
    SLIDE          = 6
    FLICK          = 7


GUI_TOUCH_MSG_ID          = 109
GUI_TOUCH_REPLY_UNHANDLED = 0x0400001F
GUI_TOUCH_OFFSCREEN_XY    = 999


class ShutterEvent(IntEnum):
    """Raw shutter state-machine events posted via `s2_post_event` (`0x60415e53`)."""
    S1_DOWN = 0x02000100
    S1_UP   = 0x02010100
    S2_DOWN = 0x02000101
    S2_UP   = 0x02010101


class GuiState(IntEnum):
    """16-bit GUI screen IDs read via `movhu (0x62ce5864), d0` (`LG_GUI` = `(child << 8) | parent`)."""
    LIVE_VIEW     = 0x0801   # Ordinary shooting Live View (parent=1, child=8)
    SCP           = 0x0304   # Super Control Panel (parent=4, child=3)
    QUALITY_PANEL = 0x1604   # Still/Movie Image Quality quick panel
    WB_PANEL      = 0x1704   # White Balance quick panel
    PICTURE_MODE  = 0x1804   # Picture Mode / Color Wheel / Film strip panel
    MENU          = 0x020B   # Main tabbed Menu (`SS_MENU/ID_ST_MENU`: parent=0x0b, child=0x02)


class SystemGlobals:
    """Key hardware & OS state addresses on OM-3 v1.1."""
    CPU_CORE_ID  = 0x00008050   # u32: current MN103E core index (0..3)
    USCLK        = 0x98900284   # u32: 31-bit 1 MHz down-counter ((start - now) & 0x7fffffff)
    MS_A         = 0x603692f8   # u32: SD card mount state (0xf000 = mounted)
    MS_B         = 0x60369300
    MS_C         = 0x60369308
    HLS_TID      = 0x62b4dd14   # u16: Shooting / HLS task ID
    STATE        = 0x62b4dd16   # u16: Caduceus pool offset + 1 (0 = not yet loaded)
    LG_GUI       = 0x62ce5864   # u16: Active Genifa GUI state ID
    UI_DIAL      = 0xa32d9d0c   # u8 (uncached): Physical PASM/B/C1-C5 mode dial
    UI_PSW       = 0xa32d9d0d   # u8 (uncached): Photo/Video/S&Q lever (2 = Still Photo)
    EYE_WORD     = 0xa32c1c30   # u8 (uncached, READ WITH movbu!): 1 = Rear TFT, 2 = EVF (upper bytes hold 0x0300!)
    SEC_READY    = 0xa32de58c   # u32 (uncached): Staged section-loaded bitmask (bit 5 = 0x20 = Sec 6/.ext11..13)
    SECBITS      = 0xa32de590   # u32 (uncached): All 10 sections loaded when (& 0x3ff) == 0x3ff
    A53_PWR_BYTE = 0xa32a8749   # u8 (uncached): Non-zero when companion Cortex-A53 is powered


def emit_sec6_trampoline_asm(
    trampoline_label: str,
    ext13_target: str,
    stock_fallback: str,
    trampoline_section: str = '.ext1',
) -> str:
    """Emit a staged-boot safe trampoline in `.ext1`/`.fb_runtime` that checks `SEC_READY & 0x20`
    before jumping into `.ext6`/`.ext11`/`.ext12`/`.ext13` (prevents folded-LCD cold-boot crash)."""
    return (
        f'.section {trampoline_section},"ax"\n'
        f'{trampoline_label}:\n'
        f' mov (0x{SystemGlobals.SEC_READY:08x}),d0\n'
        ' btst 0x20,d0\n'
        f' beq {stock_fallback}\n'
        f' jmp {ext13_target}\n'
    )
