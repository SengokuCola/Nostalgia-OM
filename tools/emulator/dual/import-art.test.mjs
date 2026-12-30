import {test} from 'node:test';
import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import {mkdtempSync,readFileSync,rmSync,writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join,resolve} from 'node:path';
import {applyOps} from '../../../firmware/ep1_patch.mjs';
import {filmBoxArt} from '../../../firmware/src/ep1/film-box.mjs';
import {importArtOps} from '../../../firmware/src/ep1/import-art.mjs';
import {readFirmware,loadCore} from './firmware.mjs';
import {machine,B0} from './ui-core.mjs';
import {paintGlyph} from './lcd.mjs';

const {EP1_V26:base,OM3_TOOLCHAIN:tc,OM3_EMU}=process.env;
const native={skip:!base || !tc || !OM3_EMU};
const atlas=0x6f334400, gpu=0xaf63f000;

function compile(offset,symbols){
  const dir=mkdtempSync(join(tmpdir(),'ep1-import-art-'));
  try {
    const addr='0x'+(B0+Number(offset)).toString(16);
    const tool=(name,...args)=>execFileSync(resolve(tc,name),args,{cwd:dir});
    writeFileSync(join(dir,'art.ld'),`SECTIONS { ${symbols} .text ${addr} : { *(.text) } }`);
    tool('gas/as-new','--fatal-warnings','-o','art.o',
      resolve(import.meta.dirname,'../../../firmware/src/ep1/import-art.s'));
    tool('ld/ld-new','--no-relax','-T','art.ld','-e',addr,'-o','art.elf','art.o');
    tool('binutils/objcopy','-O','binary','-j','.text','art.elf','art.bin');
    return readFileSync(join(dir,'art.bin'));
  } finally {
    rmSync(dir,{recursive:true,force:true});
  }
}

test('E068 import artwork protects both reservations',()=>{
  const rom=Buffer.alloc(0x6f645000-B0,255);
  for(const [addr,why] of [[0x6f1b5000,/code region/],[0x6f644fff,/bitmap region/]]){
    rom[addr-B0]=0;
    assert.throws(()=>importArtOps([rom],compile),why);
    rom[addr-B0]=255;
  }
  assert.throws(()=>importArtOps([rom],()=>Buffer.alloc(513)),/oversized/);
});

test('E068 converts OM3L labels and updates only their current and two adjacent faces',native,async()=>{
  const original=readFirmware(base).blocks;
  const blocks=applyOps(original,importArtOps(original,compile));
  const {mem,run}=machine({blocks,core:await loadCore()});
  const convert=(d0,a0)=>run('OM3L',0x6f1b5000,{d0,a0,frame:20,mask:0xf0}).d0;
  const expected=filmBoxArt();
  const ram=Buffer.alloc(6*4096,0x55);
  const lut=Buffer.from(Array.from({length:4096},(_,n)=>80+(n*17+(n>>4)*11+(n>>8)*7)%176));
  mem.dbgWrite(gpu,ram);
  mem.dbgWrite(0x6f340000,lut);
  assert.equal(convert(1,0xaf634000),1); // no atlas yet
  mem.dbgWrite(atlas,expected);
  assert.equal(convert(6,0xaf634000),1);
  assert.equal(convert(0,0),1);
  assert.deepEqual(Buffer.from(mem.dbgRead(gpu,ram.length)),ram);

  for(let slot=0;slot<6;slot++){
    const source=slot&1 ? 0x6f33c010+slot*608 : 0xaf634000+1648+96+1024*slot;
    const src=Buffer.from(Array.from({length:592},(_,i)=>(i*31+slot*97+Math.floor(i/31))&255));
    mem.dbgWrite(source,src);
    assert.equal(convert(slot,source),0);
    assert.deepEqual(Buffer.from(mem.dbgRead(source,src.length)),src);
    const pos=4096*slot;
    const colors=Array.from({length:4},(_,i)=>{
      const p=i*4;
      return lut[(src[p]>>4)*256+(src[p+1]>>4)*16+(src[p+3]>>4)];
    });
    for(const [w,offset] of [[48,pos],[32,pos+2560]]){
      const sample=n=>Math.floor((n+0.5)*48/w);
      ram.writeUInt32LE((7<<24)|((w-1)<<12)|(w-1),offset);
      for(let y=0;y<w;y++)for(let x=0;x<w;x++){
        const i=sample(y)*48+sample(x);
        const value=src[16+(i>>2)]>>(6-2*(i&3))&3;
        ram[offset+4+w*y+x]=colors[value];
      }
    }
    const mode=slot+6;
    for(const [row,face] of [[mode,2],[mode-1,3],[(mode+1)%12,1]]){
      const at=80+104*row+20*face;
      expected.writeUInt32LE(gpu+pos+(face===2?0:2560),at+4);
      expected.writeUInt16LE(0x8007,at+12);
      expected.writeUInt16LE(255,at+14);
      expected.writeUInt16LE(255,at+16);
      expected.writeUInt16LE(255,at+18);
    }
    assert.deepEqual(Buffer.from(mem.dbgRead(atlas,expected.length)),expected);
    assert.deepEqual(Buffer.from(mem.dbgRead(gpu,ram.length)),ram);
  }
});
