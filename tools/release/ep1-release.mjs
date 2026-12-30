/** Export only edits, never a base image, original bytes, or local paths.
 * node tools/ep1-release.mjs <ep1-build-dir> <pen-ep-mods/builds/e-p1-v26.json>
 */
import {readFileSync, writeFileSync} from 'node:fs';
import {join} from 'node:path';
import {STOCK, V26, sha256, readFirmware} from '../../firmware/ep1_container.mjs';
import {applyOps, encodeFirmware} from '../../firmware/ep1_patch.mjs';
import {applyEp1} from '../../spectra/src/ep1-engine.mjs';

const [dir, recipeFile] = process.argv.slice(2);
const recipe = JSON.parse(readFileSync(recipeFile));
const meta = JSON.parse(readFileSync(join(dir,'build.json')));
const version = readFileSync('firmware/VERSION','utf8').trim().split(' ')[0];
if (meta.model !== 'E068' || meta.baseHash !== V26 || recipe.stock_sha256 !== STOCK ||
    recipe.sha256 !== V26 || meta.version !== version) throw Error('Unexpected model, version or base');
const base = readFirmware(join(dir,'base-2.6.bin'));
const expected = readFileSync(join(dir,'E068-development.bin'));
if (base.hash !== V26 || sha256(expected) !== meta.package_sha256 ||
    !encodeFirmware({...base,blocks:applyOps(base.blocks,meta.ops)}).equals(expected))
  throw Error('E068 reconstruction failed');
const compact = ops => ops.map(op => [op.block, Number(op.offset), op.new ?? op.parts]);
const patch = {model:meta.model,version,size:expected.length,stock:STOCK,base:V26,
  result:meta.package_sha256,upstream:compact(recipe.ops),edits:compact(meta.ops)};
await applyEp1(readFileSync(join(dir,'base-2.6.bin')),patch);
writeFileSync('spectra/src/data/ep1-patch.json',JSON.stringify(patch)+'\n');
console.log('Verified E068',version,patch.result);
