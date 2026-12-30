import { describe, expect, it } from 'vitest';
import { readFileSync } from 'node:fs';
import { applyEp1 } from '../src/ep1-engine.mjs';
import patch from '../src/data/ep1-patch.json';
import { emptyBank, profilesBin } from '../src/om3';
import { buildPhysicalCardFilesAsync, makePhysicalLook, readPhysBin } from '../src/physical/physbin';
import { crc32 } from '../src/format';

describe('E-P1 release and card compatibility', () => {
  it('rejects a different camera and modified inputs before patching', async () => {
    expect(patch.version).toBe(readFileSync('../firmware/VERSION','utf8').split(' ')[0]);
    await expect(applyEp1(new Uint8Array(32),patch)).rejects.toThrow('E-P1');
    await expect(applyEp1(new Uint8Array(patch.size),patch)).rejects.toThrow('SHA-256');
  });

  it('binds the same Y33 to the selected roll without exporting A53 payloads', async () => {
    const bank = emptyBank();
    bank[0][1] = makePhysicalLook('gold_ultra');
    const looks = profilesBin(bank,28);
    const files = await buildPhysicalCardFilesAsync(looks,bank,undefined,true);
    expect(files.map(f => f.name)).toEqual(['PHYS.BIN','P01.Y33']);
    const [index, roll] = files;
    expect(readPhysBin(index.data,looks)[1]?.stockId).toBe('gold_ultra');
    expect(new DataView(index.data.buffer).getUint32(32+64+40,true)).toBe(crc32(roll.data));
    const shared = await buildPhysicalCardFilesAsync(looks,bank);
    expect(shared[1].data).toEqual(roll.data);
    expect(shared[2].name).toBe('P01.PHF');
  });
});
