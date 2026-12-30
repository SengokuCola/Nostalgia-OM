import { expect, it } from 'vitest';
import { RollCabinet } from '../src/cabinet';
import { blankProfile, emptyBank } from '../src/om3';

it('restores shared rolls, loose rolls and camera slot order without merging identically named recipes', () => {
  const cabinet = new RollCabinet();
  const loose = blankProfile('Gold');
  const shared = blankProfile('Gold');
  const portrait = emptyBank(), travel = emptyBank();
  portrait[0][2] = travel[3][4] = shared;
  cabinet.register(loose);
  const stored = cabinet.encode('portrait', {portrait, travel});
  const restored = RollCabinet.decode(stored);
  expect(restored.cabinet.encode(restored.current, restored.lists)).toBe(stored);
  expect(restored.cabinet.rolls.size).toBe(2);
  expect(restored.lists.portrait[0][2]).toBe(restored.lists.travel[3][4]);
  restored.lists.portrait[0][2] = null;
  expect(restored.lists.travel[3][4]?.name).toBe('Gold');
  expect(restored.cabinet.rolls.size).toBe(2);
});

it('normalizes legacy physical computeMode names on decode (isp_equiv -> real, om3_h10_fast -> fast)', () => {
  const cabinet = new RollCabinet();
  const a = blankProfile('Portra 160');
  const b = blankProfile('Gold 200');
  (a as unknown as { physical: Record<string, unknown> }).physical = {
    stockId: 'portra160_portra',
    computeMode: 'isp_equiv',
    inversion: 'usgs',
    exposureEv: 0,
    dirScale: 1,
    autoExposure: true,
    enableMtf: true,
    enableHalation: true,
    enableAdjacency: true,
    enableGrain: true,
    instantSemantic: false,
  };
  (b as unknown as { physical: Record<string, unknown> }).physical = {
    stockId: 'gold_ultra',
    computeMode: 'om3_h10_fast',
    inversion: 'usgs',
    exposureEv: 0,
    dirScale: 1,
    autoExposure: true,
    enableMtf: true,
    enableHalation: true,
    enableAdjacency: true,
    enableGrain: true,
    instantSemantic: false,
  };
  const bank = emptyBank();
  bank[0][0] = a;
  bank[0][1] = b;
  const restored = RollCabinet.decode(cabinet.encode('Default', { Default: bank }));
  expect(restored.lists.Default[0][0]?.physical?.computeMode).toBe('real');
  expect(restored.lists.Default[0][1]?.physical?.computeMode).toBe('fast');
});
