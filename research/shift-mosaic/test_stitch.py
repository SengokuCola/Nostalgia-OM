import tempfile
import unittest
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter, shift

from stitch import blend, crop_bounds, estimate_offset, srgb_linear, stitch, validate_grid


class MosaicTests(unittest.TestCase):
    def setUp(self):
        rng = np.random.default_rng(27)
        self.master = rng.integers(0, 256, (300, 430, 3), dtype=np.uint8)
        self.width, self.height = 320, 240

    def capture(self, x, y):
        return self.master[y:y+self.height, x:x+self.width]

    def test_centred_three_and_nine(self):
        with tempfile.TemporaryDirectory() as folder:
            for mode, rows in [("apsc", [0, 22, 44]), ("xpan", [22])]:
                paths = []
                for y in rows:
                    for x in (0, 26, 52):
                        path = Path(folder) / f"{x}_{y}.png"
                        Image.fromarray(self.capture(x, y)).save(path)
                        paths.append(path)
                paths = [paths[-1], *paths[:-1]]  # The reference may be a corner.
                image, info = stitch(paths, mode)
                x, y, w, h = info["crop_in_first_frame_coordinates"]
                self.assertEqual(w, 372)
                self.assertEqual(h, 248 if mode == "apsc" else 137)
                target = self.master[y+rows[-1]:y+rows[-1]+h, x+52:x+52+w]
                np.testing.assert_allclose(image, srgb_linear(target.astype(np.float32)/255), atol=1e-6)

    def test_noninteger_and_no_invalid_edge(self):
        gray = gaussian_filter(self.master[..., 0].astype(np.float32), 1.)
        translated = shift(gray, (.35, -11.66), order=1, mode="reflect")
        off, matches = estimate_offset(gray, translated)
        np.testing.assert_allclose(off, [11.66, -.35], atol=.12)
        self.assertGreaterEqual(matches, 5)
        positions = [(0, 0), (7.45, -.25), (-7.3, .85)]
        b = crop_bounds(positions, 320, 240, "xpan")
        result = blend([np.ones((240, 320, 3), np.float32)]*3, positions, b)
        np.testing.assert_allclose(result, 1)

    def test_unreliable_input(self):
        with self.assertRaises(ValueError):
            validate_grid([(0, 0), (0, 0), (20, 0)], "xpan")
        with self.assertRaises(ValueError):
            validate_grid([(x, y) for x in (-10, 0, 10) for y in (-10, 0, 10)][:-1]+[(0, 0)], "apsc")
        blank = np.ones((200, 240), np.float32)
        with self.assertRaisesRegex(ValueError, "texture"):
            estimate_offset(blank, blank)
        with self.assertRaises(ValueError):
            crop_bounds([(0, 0)]*3, 320, 240, "xpan")


if __name__ == "__main__":
    unittest.main()
