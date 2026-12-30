import {test} from 'node:test';
import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import {mkdtempSync,readFileSync,rmSync,writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join,resolve} from 'node:path';
import {applyOps} from '../../../firmware/ep1_patch.mjs';
import {importNameOps} from '../../../firmware/src/ep1/import-name.mjs';
import {filmExifOps} from '../../../firmware/src/ep1/film-exif.mjs';
import {chineseMenuOps,filmIds} from '../../../firmware/src/ep1/menus.mjs';
import {readFirmware,loadCore} from './firmware.mjs';
import {machine,B0} from './ui-core.mjs';
import {selectedExif} from './exif.mjs';

const {EP1_V26:base,OM3_TOOLCHAIN:tc,OM3_EMU}=process.env;
const native={skip:!base || !tc || !OM3_EMU};
const origin=0xafe5f100;

function compile(offset,symbols) {
  const dir=mkdtempSync(join(tmpdir(),'ep1-import-name-'));
  try {
    const addr='0x'+(B0+Number(offset)).toString(16);
    const tool=(name,...args)=>execFileSync(resolve(tc,name),args,{cwd:dir});
    writeFileSync(join(dir,'name.ld'),`SECTIONS { ${symbols} .text ${addr} : { *(.text) } }`);
    tool('gas/as-new','--fatal-warnings','-o','name.o',
      resolve(import.meta.dirname,'../../../firmware/src/ep1/import-name.s'));
    tool('ld/ld-new','--no-relax','-T','name.ld','-e',addr,'-o','name.elf','name.o');
    tool('binutils/objcopy','-O','binary','-j','.text','name.elf','name.bin');
    return readFileSync(join(dir,'name.bin'));
  } finally {
    rmSync(dir,{recursive:true,force:true});
  }
}

async function fixture() {
  const {blocks}=readFirmware(base);
  const ops=[...filmExifOps(blocks),...importNameOps(blocks,compile),...chineseMenuOps(blocks[1])];
  const patched=applyOps(blocks,ops);
  const core=await loadCore();
  const {mem,run,u32}=machine({blocks:patched,core,limit:20_000_000});
  function language(index) {
    const row=32+16*index, data=patched[1];
    const start=data.readUInt32LE(row)-0x40700020;
    const bytes=data.subarray(start,start+data.readUInt32LE(row+4));
    mem.dbgWrite(origin,bytes);
    mem.st32(0x6018bf14,origin);
    return bytes;
  }
  function read(names) {
    let count=0;
    mem.st16(0x602090cc,1);
    run('SD loader',0x6f1b300c,{frame:20,mask:0xf0,handlers:{
      0x6f1bc9e7:['read LUT1',0xf0,76,(_d0,_d1,request)=>{
        const name=names[count++];
        if(name===undefined)return 1;
        const lut=Buffer.alloc(722);
        lut.write('LUT1');
        if(name!==null){lut.writeUInt16LE(32,6); lut.write(name,706)}
        mem.dbgWrite(u32(request+20),lut);
        mem.st32(request+28,lut.length);
        return 0;
      }],
    }});
    return count;
  }
  function lookup(id){
    return run('text descriptor',0x6f52bfc6,{d0:id+56,mask:0x80,frame:16}).a0;
  }
  // Trace the actual native glyph submissions, without host label overrides.
  function draw(id) {
    const cmd=0x60012000, job=0x60020000, glyphs=[];
    mem.st32(0x6025c7e8,0x60030000);
    mem.st16(cmd,22); mem.st16(cmd+12,24); mem.st16(cmd+14,40);
    mem.st32(cmd+48,0x60010000); mem.st32(cmd+24,id+56);
    run('OSD 22',0x6f52de5e,{a0:cmd,frame:8,mask:0x20,handlers:{
      0x6f200057:['display',0xc0,20,()=>0x60060000],
      0x6f1a0644:['allocate',0,4,()=>{core.cpu.R[core.cpu.A0]=job}],
      0x6f1a0653:['release',0x80,8,()=>0],
      0x6f1c0401:['language',0xc0,12,()=>u32(origin)],
      0x6f529c93:['submit',0,4,(_d0,_d1,a)=>{glyphs.push(u32(a+20));return 0}],
    }});
    return glyphs;
  }
  return {core,mem,u32,language,read,lookup,draw};
}

test('reject modified E068 name copy, text lookup and occupied storage',()=>{
  assert.throws(()=>importNameOps([Buffer.alloc(0)],compile),/LUT1 name copy/);
  if(!base)return;
  const {blocks}=readFirmware(base);
  for(const [addr,why] of [[0x6f1b33da,/LUT1/],[0x6f52c010,/GUI/],[0x6f1b4c7f,/reservation/]]){
    blocks[0][addr-B0]^=1;
    assert.throws(()=>importNameOps(blocks,compile),why);
    blocks[0][addr-B0]^=1;
  }
});

test('E068 ART names survive all language reloads without writing into a language bank',native,async()=>{
  const {mem,core,u32,language,read,lookup,draw}=await fixture();
  const names=['LEMON 200','A','0123456789ABCDE','FOUR!','BW 400','6'];
  const cn=language(5);
  assert.equal(read(names),6);
  assert.deepEqual(Buffer.from(mem.dbgRead(origin,cn.length)),cn);
  for(let i=0;i<34;i++){
    const bank=language(i);
    const table=u32(origin+16),page=u32(u32(u32(origin+24)));
    // Outside standalone Film Box (0xaf5e7ff4 == 0), factory ART names stay intact.
    mem.st32(0xaf5e7ff4,0);
    for(const id of filmIds)assert.equal(lookup(id),table+id*16);
    // Inside standalone Film Box (0xaf5e7ff4 == 'FBOX'), SD film names are resolved.
    mem.st32(0xaf5e7ff4,0x46424f58);
    for(const [slot,id] of filmIds.entries()){
      const entry=lookup(id);
      assert.equal(u32(entry),0xaf1b4210+slot*40);
      assert.deepEqual(mem.dbgRead(entry+4,12),mem.dbgRead(table+id*16+4,12));
      assert.deepEqual(draw(id),[...names[slot]].map(ch=>u32(page+8*ch.charCodeAt(0)+4)));
    }
    for(const id of [57,64,368])assert.equal(lookup(id),table+id*16);
    assert.deepEqual(Buffer.from(mem.dbgRead(origin,bank.length)),bank);
  }
  assert.equal(read([]),0);
  language(6);
  const shot=selectedExif(core,{selected:7,name:names[0]},70);
  assert.equal(shot.jpeg,'OLYMPUS DIGITAL CAMERA');
  assert.equal(shot.orf,shot.jpeg);
});

test('E068 keeps English EXIF and ignores absent, unnamed or invalid LUT1 records',native,async()=>{
  const {core,u32,mem,language,read,lookup}=await fixture();
  language(1);
  const entry=id=>u32(origin+16)+id*16;
  const names=['SD FILM',null,undefined,'','\x1f','1234567890123456'];
  assert.equal(read(names),6);
  assert.equal(u32(entry(61)),0xaf1b4210);
  for(const id of filmIds.slice(1))assert.equal(lookup(id),entry(id));
  const shot=selectedExif(core,{selected:7,name:names[0]},70);
  assert.deepEqual([shot.jpeg,shot.orf],[names[0],names[0]]);
  language(5);
  mem.st32(0xaf5e7ff4,0x46424f58);
  for(const word of [0,0xffffffff,0x10000,0x10010,0x20001]){
    mem.st32(0xaf1b4210,word);
    assert.equal(lookup(61),entry(61));
  }
});
