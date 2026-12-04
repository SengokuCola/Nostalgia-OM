"""Shooting Screen & EVF HUD Reverse-Engineered Schema (`0x6122fb93` / `.hook_si` `0x6123043d`).

Maps every item buffer on the OM-3 shooting-screen updater's stack (`(SI_FR + slot, sp)`),
the `this` display-target / info-page fields (working identically on Rear TFT LCD and
1024x768 EVF), and Data Store item `0` (`ds_get = 0x610cd5ac`, `ds_put = 0x610cd5c4`).
"""
from __future__ import annotations
from dataclasses import dataclass
from enum import Enum

SI_UPDATER_ADDR = 0x6122fb93
SI_HOOK_ADDR    = 0x6123043d
SI_BACK_ADDR    = 0x61230443
SI_GET44_ADDR   = 0x610fd8ef
DS_GET_ADDR     = 0x610cd5ac   # call ds_get,[],4      (a0=buf, d0=item_id, d1=len) -> d0 ok
DS_PUT_ADDR     = 0x610cd5c4   # call ds_put,[d2,a2],16 (a0=buf, d0=item_id, d1=len, a1=0)


class ThisOffsets:
    """Byte offsets inside the shooting-screen updater's `this` (`(12, sp)` at `.hook_si`)."""
    IS_MOVIE       = 2116   # u32: 1 = Movie live view, 0 = Still photo live view
    DISPLAY_TARGET = 6916   # u32: 0 = Rear TFT LCD (900x600), 5 = EVF (1024x768)
    INFO_PAGE      = 6992   # u32: 19 = Info 1, 20 = Info 2, 23 = Info 3, 3 = Image Only


class HudField(str, Enum):
    """Semantic Live View / EVF HUD elements controlled via updater stack buffers."""
    SHOOTING_MODE           = 'shooting_mode'
    SHUTTER_SPEED           = 'shutter_speed'
    APERTURE                = 'aperture'
    ISO                     = 'iso'
    EXPOSURE_COMP_VALUE     = 'exposure_comp_value'
    EXPOSURE_LEVEL_BAR      = 'exposure_level_bar'
    WHITE_BALANCE           = 'white_balance'
    PICTURE_MODE_BADGE      = 'picture_mode_badge'
    IMAGE_STABILIZER        = 'image_stabilizer'
    AF_MODE                 = 'af_mode'
    SUBJECT_DETECTION       = 'subject_detection'
    DRIVE_MODE              = 'drive_mode'
    METERING                = 'metering'
    IMAGE_ASPECT            = 'image_aspect'
    STILL_QUALITY           = 'still_quality'
    MOVIE_QUALITY           = 'movie_quality'
    FLASH_MODE              = 'flash_mode'
    STILL_REMAINING         = 'still_remaining'
    MOVIE_TIME_REMAINING    = 'movie_time_remaining'
    TOUCH_SHUTTER_TAB       = 'touch_shutter_tab'
    FOCAL_LENGTH_AND_BADGES = 'focal_length_and_badges'
    SECONDARY_TOP_STATUS    = 'secondary_top_status'


@dataclass(frozen=True)
class HudFieldSpec:
    field: HudField
    slot: int                  # Updater stack offset (`(SI_FR + slot, sp)`)
    data_item: int             # Backing Genifa data-store item ID
    byte_offsets: tuple[int, ...]
    description: str


HUD_FIELD_SPECS: dict[HudField, HudFieldSpec] = {
    HudField.SHOOTING_MODE:           HudFieldSpec(HudField.SHOOTING_MODE,           4,  38, (0, 1),                'P/A/S/M/B/C1-C4 mode icon (u16)'),
    HudField.ISO:                     HudFieldSpec(HudField.ISO,                     4,  38, (2,),                  'ISO sensitivity readout'),
    HudField.SUBJECT_DETECTION:       HudFieldSpec(HudField.SUBJECT_DETECTION,       4,  38, (3,),                  'Face / Eye / Subject detection icon'),
    HudField.METERING:                HudFieldSpec(HudField.METERING,                4,  38, (35,),                 'ESP / Center / Spot metering icon'),
    HudField.AF_MODE:                 HudFieldSpec(HudField.AF_MODE,                 4,  38, (36,),                 'S-AF / C-AF / MF badge'),
    HudField.IMAGE_STABILIZER:        HudFieldSpec(HudField.IMAGE_STABILIZER,        4,  38, (38,),                 'S-IS mode badge'),
    HudField.WHITE_BALANCE:           HudFieldSpec(HudField.WHITE_BALANCE,           4,  38, (39, 401, 404, 405),   'WB mode icon + Kelvin readout'),
    HudField.DRIVE_MODE:              HudFieldSpec(HudField.DRIVE_MODE,              4,  38, (40,),                 'Single / Sequential / Self-timer icon'),
    HudField.IMAGE_ASPECT:            HudFieldSpec(HudField.IMAGE_ASPECT,            4,  38, (48,),                 '4:3 / 3:2 / 16:9 / 1:1 / XPan badge'),
    HudField.STILL_QUALITY:           HudFieldSpec(HudField.STILL_QUALITY,           4,  38, (49,),                 'LF / LN / RAW still quality badge'),
    HudField.MOVIE_QUALITY:           HudFieldSpec(HudField.MOVIE_QUALITY,           4,  38, (50,),                 '4K 30p / FHD movie format badge'),
    HudField.FLASH_MODE:              HudFieldSpec(HudField.FLASH_MODE,              4,  38, (55,),                 'Flash status icon'),
    HudField.PICTURE_MODE_BADGE:      HudFieldSpec(HudField.PICTURE_MODE_BADGE,      4,  38, (60, 61),              'COLOR 1-4 / MONO / FILM 1-20 badge (u16)'),
    HudField.STILL_REMAINING:         HudFieldSpec(HudField.STILL_REMAINING,         8,  34, (8, 9, 12),            'Remaining still frames counter (u16 + flag)'),
    HudField.MOVIE_TIME_REMAINING:    HudFieldSpec(HudField.MOVIE_TIME_REMAINING,    8,  34, (16,),                 'Remaining movie recording time [HH:MM]'),
    HudField.EXPOSURE_LEVEL_BAR:      HudFieldSpec(HudField.EXPOSURE_LEVEL_BAR,      80, 32, (84, 88),              '-3..0..+3 exposure tick scale bar'),
    HudField.TOUCH_SHUTTER_TAB:       HudFieldSpec(HudField.TOUCH_SHUTTER_TAB,       72, 31, (75,),                 'Left-edge touch shutter / AF pad icon'),
    HudField.FOCAL_LENGTH_AND_BADGES: HudFieldSpec(HudField.FOCAL_LENGTH_AND_BADGES, 44, 39, (4, 5, 18, 19, 21, 26, 27, 30), 'Lens focal length (mm) & secondary badges'),
    HudField.SECONDARY_TOP_STATUS:    HudFieldSpec(HudField.SECONDARY_TOP_STATUS,    20, 20, (12,),                 'Top secondary status flag'),
    HudField.EXPOSURE_COMP_VALUE:     HudFieldSpec(HudField.EXPOSURE_COMP_VALUE,     80, 32, (5, 6, 80),            'Numeric EV compensation readout + dial icon'),
    HudField.SHUTTER_SPEED:           HudFieldSpec(HudField.SHUTTER_SPEED,           88, 33, (0, 4, 7),             'Shutter speed readout'),
    HudField.APERTURE:                HudFieldSpec(HudField.APERTURE,                88, 33, (24, 28),              'Aperture F-stop readout'),
}

# Global camera data-store items accessed via `ds_get` / `ds_put` (table at 0x603701a4)
DATA_STORE_ITEMS: dict[int, dict[str, object]] = {
    0:  {'length': 90,  'bt_wifi_offsets': (41, 43), 'description': 'Top-left Bluetooth / Wi-Fi connection pill'},
    20: {'length': 24,  'description': 'Secondary top status block (slot 20)'},
    31: {'length': 88,  'description': 'Touch screen status block (slot 72)'},
    32: {'length': 96,  'description': 'Exposure compensation & meter block (slot 80)'},
    33: {'length': 40,  'description': 'Shutter speed & aperture block (slot 88)'},
    34: {'length': 24,  'description': 'Remaining shots & movie time block (slot 8)'},
    38: {'length': 464, 'description': 'Primary shooting-screen icon/readout block (slot 4)'},
    39: {'length': 40,  'description': 'Lens focal length & auxiliary badges block (slot 44)'},
}


@dataclass(frozen=True)
class HudPreset:
    """Defines a cumulative minimalist HUD tier (`mode >= 1`) by the fields it keeps visible."""
    mode: int
    name: str
    keep_fields: frozenset[HudField]
    mask_bt_wifi_pill: bool = True


LEICA_HUD_PRESETS: tuple[HudPreset, ...] = (
    HudPreset(
        mode=1,
        name='曝光+张数 (Exposure + Shots)',
        keep_fields=frozenset({
            HudField.SHUTTER_SPEED,
            HudField.APERTURE,
            HudField.ISO,
            HudField.EXPOSURE_COMP_VALUE,
            HudField.STILL_REMAINING,
        }),
    ),
    HudPreset(
        mode=2,
        name='仅曝光 (Exposure Triad Only)',
        keep_fields=frozenset({
            HudField.SHUTTER_SPEED,
            HudField.APERTURE,
            HudField.ISO,
        }),
    ),
)


def emit_hud_table_asm(
    presets: tuple[HudPreset, ...] = LEICA_HUD_PRESETS,
    label: str = 'si_min_tab',
    macro: str = 'SIMF',
) -> str:
    """Emit word-aligned MN103E `{u8 min_mode, u8 slot, u16 offset}` table for `si_min_apply`."""
    ordered = sorted(presets, key=lambda p: p.mode)
    # Check cumulative monotonicity: higher mode keeps a subset of lower mode's kept fields
    for prev, cur in zip(ordered, ordered[1:]):
        if not cur.keep_fields <= prev.keep_fields:
            raise ValueError(f'Preset mode {cur.mode} must keep a subset of mode {prev.mode} for cumulative table walk')

    lines = [
        f' .macro {macro} mode, slot, off',
        ' .byte \\mode, \\slot',
        ' .hword \\off',
        ' .endm',
        ' .balign 4',
        f'{label}:',
    ]
    already_cleared: set[HudField] = set()
    all_fields = list(HUD_FIELD_SPECS.keys())
    for preset in ordered:
        lines.append(f' /* Mode {preset.mode}: {preset.name} */')
        for f in all_fields:
            if f in preset.keep_fields or f in already_cleared:
                continue
            spec = HUD_FIELD_SPECS[f]
            for idx, off in enumerate(spec.byte_offsets):
                comment = f'  /* {spec.description} */' if idx == 0 else ''
                lines.append(f' {macro} {preset.mode}, {spec.slot}, {off}{comment}')
            already_cleared.add(f)
    lines.append(' .byte 0xff, 0, 0, 0')
    lines.append(' .balign 4')
    return '\n'.join(lines) + '\n'
