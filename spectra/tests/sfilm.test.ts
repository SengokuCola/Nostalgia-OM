import { expect, it } from 'vitest';
import { createHash } from 'node:crypto';
import { makePhysicalLook } from '../src/physical/physbin';
import { PHYSICAL_STOCKS } from '../src/physical/types';
import { bakeHardwareIspBundle } from '../src/physical/hw_isp';
import { bakeA53StockPack } from '../src/physical/a53pack';
import { packSfilm, unpackSfilm, sfiArchive, sfiFiles, x1Compatible, slotName } from '../src/physical/sfilm';

const gold = makePhysicalLook('gold_ultra');
const hash = (data: Uint8Array) => createHash('sha256').update(data).digest('hex');
it('keeps P108 stock payloads and legacy APHF / Y33 bundles byte identical', async () => {
  const refs = {
    gold_ultra: 'e9d29d74fe5c9ab2012af6f64b165bbf4321d5542c6b2e1af32dbaf86090eb6a',
    portra400_portra: 'c1291865eea38ddc701ce90882b3f29c236bf150028d04ba9ec364673d7258c8',
    vision3_500t_2383: 'f1bd91574db6f7f37d2e83715e27ba124b632c8614d00d06039d12fd5bbf8c97',
    fuji_pro400h_ca: '868b5994e63d20dacb2a6e32c25c9fca0716caff3d64d9e22d886a0da86fe6d5',
  };
  for (const [id, ref] of Object.entries(refs)) {
    const look = makePhysicalLook(id);
    const b = await packSfilm(look);
    expect(hash(b.subarray(512,249856))).toBe(ref);
    expect(hash(b.subarray(249856,476160))).toBe(hash(bakeA53StockPack(look.physical!)));
    expect(hash(b.subarray(476160,496576))).toBe(hash(bakeHardwareIspBundle(look.physical!,0)));
  }
}, 30000);
it('round trips the physical catalog and edited recipe', async () => {
  const looks = PHYSICAL_STOCKS.map(s => makePhysicalLook(s.id)).filter(x1Compatible);
  expect(looks).toHaveLength(23);
  looks.push(makePhysicalLook('gold_ultra', {paperProfile:'kodak_2393',enableHalation:false,enableGrain:false},'金色 2393'));
  for (const l of looks) {
    const b = await packSfilm(l);
    expect(unpackSfilm(b)).toMatchObject({name:l.name, notes:l.notes, physical:l.physical});
    expect(unpackSfilm(b).boxLabel).toEqual(l.boxLabel);
    expect(hash(await packSfilm(unpackSfilm(b)))).toBe(hash(b));
  }
}, 60000);
it('rejects truncation, bad sections, unsupported inputs and invalid slots', async () => {
  const bytes = await packSfilm(gold);
  for (const pos of [0,32,511,512,249856,476160,496640,bytes.length-1]) {
    const bad = bytes.slice(); bad[pos] ^= 1;
    expect(() => unpackSfilm(bad)).toThrow();
  }
  expect(() => unpackSfilm(bytes.slice(0,-1))).toThrow();
  await expect(packSfilm(makePhysicalLook('instant_instax'))).rejects.toThrow();
  expect(() => slotName(33)).toThrow();
  expect(() => slotName(0)).toThrow();
  await expect(sfiFiles([{slot:1,look:gold},{slot:1,look:gold}])).rejects.toThrow();
  await expect(sfiFiles(Array(33).fill({slot:1,look:gold}))).rejects.toThrow();
});
it('keeps individual SFI payloads intact under FILM in batch exports', async () => {
  expect(() => sfiArchive([{ name: '../SF0001.sfi', data: new Uint8Array() }])).toThrow();
  expect(slotName(1)).toBe('SF0001.sfi');
  expect(slotName(32)).toBe('SF0032.sfi');
  const ref = hash(await packSfilm(gold));
  for (const n of [0,1,32]) {
    const files = await sfiFiles(Array.from({length:n}, (_,i)=>({slot:32-i,look:gold})));
    expect(files.length).toBe(n);
    const archive = sfiArchive(files);
    expect(archive.length).toBe(n);
    for (const [i,f] of files.entries()) {
      expect(f.name).toBe(slotName(32-i));
      expect(archive[i].name).toBe('FILM/' + f.name);
      expect(archive[i].data).toBe(f.data);
      expect(hash(f.data)).toBe(ref);
    }
  }
}, 30000);
