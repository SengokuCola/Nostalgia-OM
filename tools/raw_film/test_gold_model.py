import unittest

import numpy as np

from gold_model import SCHEMA, negative_density, print_srgb, render, validate_profile


class GoldModelTest(unittest.TestCase):
    def setUp(self):
        self.profile = {
            "schema": SCHEMA,
            "negative": {"mix": np.eye(3), "half_exposure": [.4, .4, .4],
                         "gamma": [1., 1., 1.], "dmax": [2., 2., 2.]},
            "print": {"matrix": np.eye(3) * 4, "bias": [-3, -3, -3], "dmax": 3.},
        }

    def test_density_half_exposure_and_uncompressed_highlights(self):
        ramp = np.broadcast_to(np.array([.4, 1., 2., 4.])[:, None], (4, 3))
        result = negative_density(ramp, self.profile)
        np.testing.assert_allclose(result[0], 1.)
        self.assertTrue(np.all(np.diff(result, axis=0) > 0))
        self.assertTrue(np.all(result < 2))
        white = render(ramp[None], self.profile)
        self.assertTrue(np.all(np.diff(white.astype(int), axis=1) > 0))
        np.testing.assert_array_equal(white, render(.5 * ramp[None], self.profile, exposure_ev=1))

    def test_print_reflectance_and_precision(self):
        # t=0 -> optical paper density 1.5 -> linear reflection about 3.16%.
        printout = print_srgb(np.array([.75, .75, .75]), self.profile)
        self.assertEqual(printout.dtype, np.float64)
        self.assertAlmostEqual(printout[0], 1.055 * (10 ** -1.5) ** (1 / 2.4) - .055)
        x = np.tile(np.linspace(-.5, .9, 800, dtype=np.float32)[None, :, None], (1, 1, 3))
        output = render(x, self.profile, bits=16)
        self.assertGreater(np.unique(output[..., 0]).size, 256)
        self.assertEqual(negative_density(x, self.profile).dtype, np.float32)
        self.assertTrue(np.isfinite(print_srgb(negative_density(x, self.profile), self.profile)).all())

    def test_reject_invalid_profile_before_rendering(self):
        self.profile["negative"]["half_exposure"] = [0, 1, 1]
        with self.assertRaisesRegex(ValueError, "half_exposure"):
            validate_profile(self.profile)
        self.profile["negative"]["half_exposure"] = [1, 1, 1]
        self.profile["print"]["dmax"] = "3"
        with self.assertRaisesRegex(ValueError, "print.dmax"):
            validate_profile(self.profile)


if __name__ == "__main__":
    unittest.main()
