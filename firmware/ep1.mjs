// E068 backend for firmware/build.py. No emulator checkout needed to build.
import {execFileSync} from 'node:child_process';
import {readFileSync,writeFileSync,mkdirSync} from 'node:fs';
import {dirname,join,resolve} from 'node:path';
import {fileURLToPath} from 'node:url';
import {parseArgs} from 'node:util';
import {readFirmware,readBuiltFirmware,sha256,STOCK,V26} from './ep1_container.mjs';
import {applyOps,encodeFirmware} from './ep1_patch.mjs';
import {chineseMenuOps} from './src/ep1/menus.mjs';
import {filmExifOps} from './src/ep1/film-exif.mjs';
import {filmBoxOps} from './src/ep1/film-box.mjs';
import {focusZoomOps} from './src/ep1/focus-zoom.mjs';
import {peakingOps} from './src/ep1/peaking.mjs';
import {importNameOps} from './src/ep1/import-name.mjs';
import {importToneOps} from './src/ep1/import-tone.mjs';
import {stillFilmOps} from './src/ep1/still-film.mjs';
import {importCardOps} from './src/ep1/import-card.mjs';
import {libraryOps} from './src/ep1/library.mjs';
import {importArtOps} from './src/ep1/import-art.mjs';

const PATCHES = fileURLToPath(new URL('./src/ep1/patches.json',import.meta.url));
const OE0 = 0x6f191420;
// BODY 2.6 copies selected sections, not the whole OE0 image. These are
// the resident sections used by the built-in E068 patches. Check the full
// span, including FF padding. Scratch RAM is initialized by the guest.
export const residentOE0 = [
  [0x6f1a0000,0x6f34a000], [0x6f34a000,0x6f4be850],
  [0x6f50c000,0x6f5cc82c], [0x6f625200,0x6f632f14],
];
export function checkResidentOps(ops) {
  for(const op of ops) {
    if(op.block!==0)continue;
    const start=OE0+Number(op.offset),end=start+op.new.length/2;
    if(!residentOE0.some(([lo,hi])=>lo<=start && end<=hi))
      throw Error('E068 patch outside loaded OE0 at 0x'+start.toString(16)+' '+op.note);
  }
}
const parse = file => JSON.parse(readFileSync(file,'utf8').replace(/^\uFEFF/,''));
const save = (file,data) => writeFileSync(file,data,{flag:'wx'});

function assemble(op, i, sourceDir, dir, tc, symbols='') {
  if (!tc) throw Error('Set OM3_TOOLCHAIN to the mn10300-elf binutils build directory');
  const {asm,...patch} = op;
  if (typeof asm!=='string' || !/^[a-z0-9_-]+\.s$/i.test(asm) ||
      op.block!==0 || op.new!==undefined || op.parts!==undefined ||
      !Number.isSafeInteger(Number(op.offset)) || Number(op.offset)<0 || Number(op.offset)>=5373888)
    throw Error('Expected a local .s source, a decoded OE0 offset and no other replacement');
  const source = readFileSync(join(sourceDir,asm));
  const prefix = join(dir,'patch-'+i);
  save(prefix+'.s',source);
  const addr = '0x'+(OE0+Number(op.offset)).toString(16);
  // Only .text is copied into OE0. Fail the link if any referenced data
  // would be discarded or the linker moves the patch to a different VMA.
  save(prefix+'.ld',`SECTIONS {
    ${symbols}
    .text ${addr} : { *(.text .text.*) }
    .unexpected : { *(.data .bss .rodata) }
    ASSERT(SIZEOF(.unexpected) == 0, "Keep all patch data in .text")
    ASSERT(ADDR(.text) == ${addr} && SIZEOF(.text) > 0, "Missing or misplaced patch .text")
  }\n`);
  const tool = (name,args) => execFileSync(resolve(tc,name),args,
    {timeout:15000,cwd:sourceDir,stdio:['ignore','pipe','pipe']});
  tool('gas/as-new',['--fatal-warnings','-o',prefix+'.o',prefix+'.s']);
  tool('ld/ld-new',['--no-relax','--orphan-handling=error','-T',prefix+'.ld',
    '-e',addr,'-o',prefix+'.elf',prefix+'.o']);
  tool('binutils/objcopy',['-O','binary','-j','.text',prefix+'.elf',prefix+'.bin']);
  return {...patch,new:readFileSync(prefix+'.bin').toString('hex')};
}

export function labelOps(label) {
  // ID 587 in the standalone menu, ID 637 in the icon-prefixed label
  // used by the running GUI. Keep counts, icon codes and terminators.
  if (typeof label!=='string' || !/^[A-Z0-9 ]{1,7}$/.test(label) || !label.trim())
    throw Error('mode2Label must be 1 to 7 uppercase ASCII letters, digits or spaces');
  const encode = s => Buffer.from(s,'utf16le').toString('hex');
  return [0x1ec712,0x1eca96,0x21f356,0x21f6da].map((offset,i) => ({
    block:1,offset:'0x'+offset.toString(16),expect:encode('NATURAL'),new:encode(label.padEnd(7)),
    note:(i<2?'Japanese':'English')+' Picture Mode 2, string '+(i%2?637:587),
  }));
}

export function rebuildBase(stock,recipeFile,dir) {
  const fw = readFirmware(stock), recipe = parse(recipeFile);
  if (fw.hash!==STOCK || recipe.stock_sha256!==STOCK || recipe.sha256!==V26)
    throw Error('Expected the E068 stock 1.4 input and pinned 2.6 recipe');
  const packed = encodeFirmware({...fw,blocks:applyOps(fw.blocks,recipe.ops)});
  if (sha256(packed)!==V26) throw Error('The supplied recipe did not reproduce 2.6');
  const file = join(dir,'base-2.6.bin');
  save(file,packed);
  return file;
}

export async function buildEp1({stock,recipeFile,out,version,sourceHash,patches=PATCHES,
  toolchain=process.env.OM3_TOOLCHAIN}) {
  if (!stock || !out || !version?.trim() || !/^[0-9a-f]{64}$/.test(sourceHash))
    throw Error('Use firmware/build.py --model E068 with a local input and new output directory');
  const config = parse(patches);
  if (config?.base!=='2.6' || !Array.isArray(config.ops) ||
      Object.keys(config).some(k=>!['base','mode2Label','ops'].includes(k) &&
        (!['chineseMenus','filmBox','focusZoom','softPeaking','omCard'].includes(k) || typeof config[k]!=='boolean')))
    throw Error('Expected 2.6 patches with an ops array');
  const path = resolve(out);
  mkdirSync(dirname(path),{recursive:true});
  mkdirSync(path);
  const baseFile = recipeFile ? rebuildBase(stock,recipeFile,path) : stock;
  const base = readFirmware(baseFile);
  if (base.hash!==V26) throw Error('E068 requires the unmodified BODY 2.6 base');
  const ops = config.ops.map((op,i) => op && Object.hasOwn(op,'asm') ?
    assemble(op,i,dirname(resolve(patches)),path,toolchain) : op);
  const builtins = ops.length;
  if (config.mode2Label!==undefined) ops.push(...labelOps(config.mode2Label));
  if (config.chineseMenus) ops.push(...chineseMenuOps(base.blocks[1],config.mode2Label),...filmExifOps(base.blocks));
  const compile = name => (offset,symbols) => Buffer.from(assemble({asm:name+'.s',block:0,offset},
    name,dirname(PATCHES),path,toolchain,symbols).new,'hex');
  if (config.filmBox) ops.push(...filmBoxOps(base.blocks,config.mode2Label,compile('film-box')));
  if (config.focusZoom) ops.push(...focusZoomOps(base.blocks,compile('focus-zoom')));
  if (config.softPeaking) ops.push(...peakingOps(base.blocks,compile('peaking')));
  if (config.omCard) ops.push(...importNameOps(base.blocks,compile('import-name')),
    ...importToneOps(base.blocks,compile('import-tone')),
    ...importCardOps(base.blocks,compile('import-card'),config.filmBox),
    ...stillFilmOps(base.blocks,compile('still-film')));
  if (config.omCard && config.filmBox) ops.push(...importArtOps(base.blocks,compile('import-art')),
    ...libraryOps(base.blocks,compile('library')));
  checkResidentOps(ops.slice(builtins));
  const blocks = applyOps(base.blocks,ops);
  const packed = encodeFirmware({...base,blocks});
  const build = {
    model:'E068',version,source_sha256:sourceHash,package_sha256:sha256(packed),
    chineseMenus:!!config.chineseMenus,filmBox:!!config.filmBox,
    focusZoom:!!config.focusZoom,softPeaking:!!config.softPeaking,omCard:!!config.omCard,
    base:config.base,baseHash:base.hash,
    patches:ops.length, changedBlocks:blocks.flatMap((b,i)=>b.equals(base.blocks[i])?[]:[i]),
  };
  if (build.package_sha256===base.hash) throw Error('E068 patch list makes no changes to the base');
  const image = join(path,'E068-development.bin');
  save(image,packed);
  const proof = {baseFile:resolve(baseFile),baseHash:base.hash,ops,outputHash:build.package_sha256};
  // Decode the on-disk result from scratch and replay every guarded edit.
  await readBuiltFirmware(image,proof);
  save(join(path,'build.json'),JSON.stringify({...build,ops},null,2)+'\n');
  return {image,build,proof};
}

if (import.meta.main) {
  try {
    const str = {type:'string'};
    const {values:v} = parseArgs({options:{
      stock:str,out:str,toolchain:str,version:str,'source-sha256':str,'v26-recipe':str,
    }});
    const {image,build} = await buildEp1({...v,sourceHash:v['source-sha256'],recipeFile:v['v26-recipe']});
    console.log('E-P1 (E068)',build.version,image,build.package_sha256);
  } catch (error) {
    console.error(error.message);
    process.exitCode = 1;
  }
}
