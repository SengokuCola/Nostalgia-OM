import { describe, expect, it } from 'vitest';
import { applyGoldDaylight } from '../src/gold-daylight';
import type { RawPreview } from '../src/raw';

const raw: RawPreview = {
  width: 6, height: 1,
  cameraRgb: Float32Array.of(.05,.08,.09, .15,.14,.12, .24,.37,.52, .8,.9,1.1, 1.2,1.4,1, .15,.20,.45),
  matrix: [[1.2,-.15,-.05],[-.08,1.13,-.05],[0,-.1,1.1]], asShot: [1.6,1,1.25],
  presets: [], iso: 200, aperture: 4, shutter: .01, highlightLoss: Uint8Array.of(0,0,0,0,255,128),
};
const ordinary = Float32Array.of(.29,.34,.31, .47,.48,.43, .65,.69,.80, .985,.97,.98, .62,.75,.8, .41,.52,.65);

describe('daylight Gold negative and print', () => {
  // Independent NumPy gold_model.negative_density/print_srgb calculation with
  // the fixed exposure anchor. Covers WB, channel mixing, EV and partial loss.
  it.each([
    [0, [.23083,.28,.29844, .45783,.42,.39204, .65990,.66420,.76588, .985,.97,.98, .62,.75,.8, .43988,.51952,.66259]],
    [.65, [.23517,.28102,.30250, .46502,.42,.39691, .66552,.66987,.77057, .985,.97,.98, .62,.75,.8, .43988,.52263,.66509]],
  ] as const)('matches the offline negative/print and preserves clipped pixels at %s EV', (ev, expected) => {
    const copy = ordinary.slice();
    applyGoldDaylight(copy, raw, ev);
    expected.forEach((n, i) => expect(copy[i]).toBeCloseTo(n, 4));
    expect(copy.slice(9, 15)).toEqual(ordinary.slice(9, 15));
  });

  it('retains the near-white guard on inputs without a sensor-loss map', () => {
    const copy = ordinary.slice();
    applyGoldDaylight(copy, { ...raw, highlightLoss: undefined }, 0);
    expect(copy.slice(9, 12)).toEqual(ordinary.slice(9, 12));
    expect(copy.slice(12, 15)).not.toEqual(ordinary.slice(12, 15));
  });
});
