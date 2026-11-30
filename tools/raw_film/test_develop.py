"""Focused regression checks for clipped CFA channels and 16-bit export."""
import tempfile
import unittest
import struct
from pathlib import Path

import numpy as np
from PIL import Image

from develop import (display_gamut, fit_camera_tone, grain_model, halation_model, highlight_estimates,
                     highlight_shoulder, load_film, om_processing, port, render, save_image, spatial)


class DevelopmentTest(unittest.TestCase):
    def test_camera_tone_keeps_raw_exposure_and_sixteen_bit_gradations(self):
        x = np.tile(np.linspace(.04, 1.4, 2048, dtype=np.float32)[None, :, None], (2, 1, 3))
        source = port.enc(highlight_shoulder(x, .65))
        reference = np.sqrt(source)
        knots = fit_camera_tone(x, reference)
        self.assertEqual(knots[0], [0., 0.])
        self.assertEqual(knots[-1], [1., 1.])
        neutral = load_film("Neutral")
        untuned = render(x, neutral, bits=16)
        tone = {"knots": knots}
        match = render(x, neutral, camera_tone=tone, bits=16)
        np.testing.assert_array_equal(untuned, render(x, neutral, camera_tone={"source": "standard RAW"}, bits=16))
        self.assertLess(np.abs(match / 65535-reference).mean(), .02)
        self.assertGreater(np.unique(match[..., 0]).size, 1000)
        self.assertGreater(int(match[1, -1, 0]), int(match[1, -32, 0]))
        self.assertGreater(int(match[0, 64, 0]), int(untuned[0, 64, 0]))
        self.assertTrue(np.all(render(x, neutral, camera_tone=tone, bits=16, exposure_ev=-1) < match))
        self.assertIsNone(fit_camera_tone(x, np.ones_like(reference)))

    def test_ordinary_picture_mode_and_both_film_markers(self):
        # Small bounded TIFF metadata fixture, with an external four-short ArtFilter.
        buf = bytearray(1000)
        buf[:4] = b"IIRO"
        struct.pack_into("<I", buf, 4, 16)
        def ifd(offset, entries):
            struct.pack_into("<H", buf, offset, len(entries))
            for i, entry in enumerate(entries):
                struct.pack_into("<HHII", buf, offset+2+12*i, *entry)
        ifd(16, [(0x10e, 2, 32, 800), (0x8769, 4, 1, 60)])
        ifd(60, [(0x927c, 7, 600, 100), (0x9286, 7, 80, 840)])
        buf[100:109], buf[112:114] = b"OM SYSTEM", b"II"
        ifd(116, [(0x2020, 13, 1, 100), (0x2040, 13, 1, 300)])
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/"capture.ORF"
            for mode, marker, pos, art, expected in [(4, b"", 800, 0, "Portrait"), (2, b"", 800, 0, "Natural"),
                    (2, b"FILM 9", 800, 0, None), (2, b"om3.1.test", 840, 0, None),
                    (4, b"", 800, 16, None), (5, b"", 800, 0, None)]:
                ifd(200, [(0x520, 3, 2, mode), (0x529, 3, 4, 450), (0x507, 3, 1, 0), (0x509, 3, 1, 0)])
                struct.pack_into("<H", buf, 550, art)
                buf[800:960] = bytes(160)
                buf[pos:pos+len(marker)] = marker
                path.write_bytes(buf)
                self.assertEqual(om_processing(path)[1], expected)

    def test_local_ratio_extends_only_missing_green(self):
        # A constant-colour surface grows brighter; green alone exceeds sensor white.
        light = np.tile(np.linspace(.60, 1.24, 64), (48, 1))
        mosaic = np.empty((96, 128), dtype=np.uint16)
        for (y, x), multiplier in zip(((0, 0), (0, 1), (1, 0), (1, 1)), (.5, 1, 1, .73)):
            mosaic[y::2, x::2] = np.rint(np.minimum(1, light * multiplier) * 4095)
        pattern = np.array([[0, 1], [3, 2]])
        colours = np.array([["R", "G"], ["G", "B"]])
        extra, report = highlight_estimates(mosaic, pattern, colours, np.zeros(4),
                                             np.full(4, 4095), np.ones(3))
        self.assertEqual(report["fully_clipped_cells"], 0)
        self.assertGreater(report["estimated_cells"], 0)
        self.assertTrue(np.all(extra[..., [0, 2]] == 0))
        self.assertTrue(np.all(extra[light < .98] == 0))
        np.testing.assert_allclose(1 + extra[light > 1.01, 1], light[light > 1.01], atol=.002)

    def test_shoulder_keeps_highlight_order_hue_and_single_channel_lights(self):
        ramp = np.array([1, 2, 4], dtype=np.float32)[:, None] * np.array([.3, .5, 1.])
        mapped = highlight_shoulder(ramp, .65)
        self.assertTrue(np.all(np.diff(mapped[:, 2]) > 0))
        self.assertTrue(np.all(mapped < 1))
        hue = (mapped[:, 1]-mapped[:, 0]) / (mapped[:, 2]-mapped[:, 0])
        np.testing.assert_allclose(hue, (.5-.3)/(1-.3))
        self.assertLess(np.ptp(mapped[-1]), np.ptp(mapped[0]))
        neon = highlight_shoulder(np.array([[0., 0., 4.]]), .65)
        self.assertEqual(float(neon[0, 0]), 0)
        self.assertEqual(float(neon[0, 1]), 0)
        self.assertGreater(float(neon[0, 2]), .95)
        midtones = np.array([[.42, .51, .6], [.15, .08, .19]])
        np.testing.assert_allclose(highlight_shoulder(midtones, .65), midtones)

    def test_rolloff_brightens_a_clipped_core_without_inventing_texture(self):
        # Fully clipped camera cells take one value after the requested tungsten
        # WB. The final colour should tend toward a bright near-neutral specular.
        rgb = np.array([1.43394, 2.33276, 2.81638], dtype=np.float32)
        image = np.tile(rgb, (8, 8, 1))
        out = render(image, load_film("CineStill 800T"), bits=16)
        self.assertTrue(np.all(out == out[0, 0]))
        self.assertGreater(int(out[0, 0].min()), 240*257)
        self.assertLess(int(np.ptp(out[0, 0])), 8*257)

    def test_last_measured_channel_drives_two_clipped_channels_on_a_bright_ramp(self):
        # OM-3 daylight sky. G and B hit sensor white well before R, and there
        # need not be an unclipped patch of sky next to a leaf edge.
        gains = np.array([2.2734375, 1, 1.65625])
        red = np.tile(np.linspace(.78, .98, 128), (24, 1))
        mosaic = np.full((48, 256), 4095, dtype=np.uint16)
        mosaic[::2, ::2] = np.rint(red * 4095)
        extra, report = highlight_estimates(mosaic, np.array([[0, 1], [3, 2]]),
                                             np.array([["R", "G"], ["G", "B"]]),
                                             np.zeros(4), np.full(4, 4095), gains)
        self.assertEqual(report["fully_clipped_cells"], 0)
        self.assertTrue(np.all(extra[..., 0] == 0))
        scene = (np.stack([red, np.ones_like(red), np.ones_like(red)], -1) + extra) * gains
        for c in (1, 2):
            np.testing.assert_allclose(scene[..., c], scene[..., 0], atol=.0004)
            self.assertTrue(np.all(np.diff(scene[..., c], axis=1) > 0))
        encoded = render(scene, load_film("Gold 200"), bits=16)
        self.assertGreater(np.unique(encoded[..., 1]).size, 50)

    def test_gamut_compression_keeps_hue_and_luma_of_bright_colours(self):
        values = np.array([[1.02, .90, 1.09], [1.08, .85, 1.02], [-.08, .2, .38], [.45, .6, .55]])
        y = values @ np.array([.299, .587, .114])
        result = display_gamut(values, y)
        np.testing.assert_allclose(result @ np.array([.299, .587, .114]), y)
        ratios = (result-y[:, None]) / (values-y[:, None])
        np.testing.assert_allclose(ratios.min(axis=1), ratios.max(axis=1))
        np.testing.assert_allclose(result[-1], values[-1])
        self.assertTrue(np.all((result >= 0) & (result <= 1)))

    def test_tiff_is_direct_sixteen_bit_srgb(self):
        import tifffile
        ramp = np.tile(np.linspace(.1, .6, 2048, dtype=np.float32)[None, :, None], (2, 1, 3))
        pixels = render(ramp, load_film("Neutral"), bits=16)
        self.assertGreater(np.unique(pixels[..., 0]).size, 1000)
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "render.tif"
            save_image(path, pixels)
            with tifffile.TiffFile(path) as tiff:
                self.assertEqual(tiff.pages[0].bitspersample, 16)
                self.assertIn(34675, tiff.pages[0].tags)
                np.testing.assert_array_equal(tiff.asarray(), pixels)
            path = Path(tmp) / "render.png"
            save_image(path, pixels)
            with Image.open(path) as png:
                self.assertIn("srgb", png.info)
            self.assertEqual(path.read_bytes()[24:26], bytes([16, 2]))

    def test_finishing_uses_camera_grain_scale_and_dark_frame_halation(self):
        film = load_film("CineStill 800T")
        full = np.full((48, 5184, 3), .4, dtype=np.float32)
        reduced = np.full((48, 1024, 3), .4, dtype=np.float32)
        for image in (full, reduced):
            spatial.film_grain(image, film, grain_model)
        self.assertAlmostEqual(float((full @ spatial.LUMA).std()*255), 10.2, delta=.5)
        self.assertLess((reduced @ spatial.LUMA).std(), (full @ spatial.LUMA).std()*.5)
        night = np.full((512, 768, 3), .03, dtype=np.float32)
        night[248:264, 376:392] = 1
        spatial.halation(night, 4, halation_model)
        self.assertGreater(night[256, 374, 0], night[256, 374, 2]+.05)
        bright = np.full_like(night, .95)
        spatial.halation(bright, 4, halation_model)
        np.testing.assert_equal(bright, np.full_like(night, .95))

    def test_finishing_preserves_high_precision_and_optional_sharpening(self):
        ramp = np.tile(np.linspace(.05, .7, 2048, dtype=np.float32)[None, :, None], (12, 1, 3))
        ramp[3:8, 900:1100] = .95
        film = load_film("Portra 400")
        base = render(ramp, film, bits=16)
        result = render(ramp, film, bits=16, finish=True)
        self.assertTrue(np.any(base != result))
        self.assertGreater(np.unique(result[..., 0]).size, 1000)


if __name__ == "__main__":
    unittest.main()
