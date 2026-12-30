import assert from 'node:assert/strict';
import {test} from 'node:test';
import {mkdtempSync,readFileSync,rmSync} from 'node:fs';
import {join} from 'node:path';
import {tmpdir} from 'node:os';
import {crc32} from 'node:zlib';
import {buildEp1} from '../../../firmware/ep1.mjs';
import {loadCore,readBuiltFirmware,sha256} from './firmware.mjs';
import {machine} from './ui-core.mjs';
import {ui,readCard,importedLuts} from './ui.mjs';
import {lcd} from './lcd.mjs';
import {tone} from './tone.mjs';
import {loadUiLanguage} from './language.mjs';

const {EP1_V26:stock,OM3_EMU,OM3_TOOLCHAIN}=process.env;
const native={skip:!stock||!OM3_EMU||!OM3_TOOLCHAIN};
const file=name=>readFileSync(new URL('../../../card/standard/'+name,import.meta.url));
const card=()=>Object.fromEntries(['LOOKS.BIN','PHYS.BIN',...Array.from({length:20},(_,i)=>
  'P'+String(i).padStart(2,'0')+'.Y33')].filter(k=>k!=='P14.Y33').map(k=>[k,file(k)]));
const refresh=b=>b.writeUInt32LE(crc32(b.subarray(12)),8);

function customBank(){
  const b=Buffer.alloc(22128);
  file('LOOKS.BIN').copy(b);
  b.fill(0,32,1632);
  b.write('MY FILM',1312);
  b[32+24]=3;
  b[32+44]=4;
  b.writeUInt32LE(crc32(b.subarray(12,1632)),8);
  b.write('OM3L',1632);
  b.writeUInt32LE(20496,1636);
  b.writeUInt32LE(crc32(b.subarray(32,1632)),1644);
  const r=1648;
  b[r]=2;
  b.set([0,128,0,128,255,128,255,128,76,85,76,255,150,44,150,21],r+96);
  b.fill(0x1b,r+112,r+688);
  b.writeUInt32LE(crc32(b.subarray(r)),1640);
  return b;
}

test('E068 shared OM3MOD card through the installed SD hook and Fn renderer',native,async t=>{
  const root=mkdtempSync(join(tmpdir(),'ep1-card-'));
  t.after(()=>rmSync(root,{recursive:true,force:true}));
  const {image,proof,build}=await buildEp1({stock,out:join(root,'build'),version:'test',sourceHash:'a'.repeat(64)});
  assert.ok(build.omCard && build.softPeaking && build.filmBox);
  const fw=await readBuiltFirmware(image,proof);
  const core=await loadCore(),language='zh-CN';
  const seed={blocks:fw.blocks,core,language};
  const run=(omCard,looks=[])=>{
    const m=machine(seed);
    loadUiLanguage(m.mem,fw.blocks[1],language);
    const sd=readCard(m,looks,omCard);
    return {m,sd,loaded:sd.map(e=>e.loaded)};
  };
  const none=Array(6).fill(false);
  await t.test('all 20 stock rolls selectable, 19 physical and one ordinary recipe',async()=>{
    const omCard=card();
    const hashes=Object.fromEntries(Object.entries(omCard).map(([k,v])=>[k,sha256(v)]));
    const curves=new Map();
    for(const first of [1,7,13,15]){
      const ids=Array.from({length:6},(_,i)=>first+i);
      if(first>1)omCard['SLOTS.TXT']=Buffer.from(ids.map(v=>String(v).padStart(2,'0')).join(' ')+'\r\n');
      const opts={...seed,omCard};
      const r=await ui({...opts,keys:['fn','right']});
      assert.equal(r.partial?.status,'passed',r.reason);
      assert.deepEqual(r.sd.map(s=>s.roll),ids);
      for(const s of r.sd){
        assert.ok(s.loaded && !s.rejected);
        assert.equal(s.file.endsWith('Y33'),s.roll!==15);
        const at=1312+16*(s.roll-1);
        assert.equal(s.name,omCard['LOOKS.BIN'].toString('ascii',at,at+16).split('\0')[0]);
        const lut=importedLuts.get(s);
        curves.set(s.roll,sha256(lut.subarray(16,528)));
      }
      const display=tone({...opts,sd:r.sd});
      assert.ok(display.slots.every(s=>s.origin==='SD'));
      const g=await lcd({...opts,fn:true,options:r.options,state:r.state});
      assert.equal(g.name,r.sd[1].name,g.reason);
      assert.deepEqual(g.trace.filmBox,first===1?['title','rail','previous','current','next','count','hint']:['title','rail','previous','current','next','count']);
      assert.equal(g.trace.labelOverride,false);
    }
    assert.equal(curves.size,20);
    assert.equal(new Set([...curves.values()].slice(0,6)).size,6);
    for(const [k,v] of Object.entries(hashes))assert.equal(sha256(omCard[k]),v);
  });
  await t.test('native LUT takes priority even when rejected, no field leakage to converted LUT',()=>{
    const lut=Buffer.alloc(722);
    lut.write('LUT1');lut.writeUInt16LE(33,6);lut.write('LOCAL',706);
    for(let i=528;i<552;i+=2)lut.writeUInt16LE(79,i);
    const {sd,loaded}=run({...card(),'SLOTS.TXT':Buffer.from('01 01 01 01 01 01\n')},[lut,null,Buffer.alloc(0)]);
    assert.deepEqual(loaded,[true,true,false,true,true,true]);
    assert.equal(sd[0].roll,undefined);
    assert.equal(sd[2].rejected,true);
    const converted=Buffer.from(importedLuts.get(sd[1]));
    const hue=Array.from({length:6},(_,i)=>converted.readInt16LE(540+i*2));
    assert.ok(hue.some(v=>v!==0) && hue.every(v=>Math.abs(v)<=16));
    assert.equal(converted.readUInt16LE(6),41);
    assert.ok(Array.from({length:64},(_,i)=>converted.readUInt16LE(574+2*i)).every(g=>g===1024));
    assert.deepEqual(importedLuts.get(sd[1]),importedLuts.get(sd[5]));
  });
  await t.test('standalone OM3P and optional OM3L, stale label falls back without losing tone',async()=>{
    const full=customBank();
    const {sd,m,loaded}=run({'LOOKS.BIN':full});
    assert.deepEqual(loaded,[true,...none.slice(1)]);
    assert.equal(m.mem.ld8(0xaf1b7f02),1);
    const pixels=()=>Buffer.from(Array.from({length:2308},(_,i)=>m.mem.ld8(0xaf63f000+i)));
    const tile=pixels();
    assert.equal(tile[4],80);
    assert.ok(importedLuts.get(sd[0]).slice(528,540).some(v=>v!==0));
    const opts={...seed,omCard:{'LOOKS.BIN':full}};
    const r=await ui({...opts,keys:['fn']});
    const screen=await lcd({...opts,options:r.options,state:r.state,fn:true});
    assert.equal(screen.name,'MY FILM',screen.reason);
    assert.equal(screen.trace.labelOverride,false);
    for(const i of [1632,1636,1640,1644,1800]){
      const bad=Buffer.from(full);bad[i]^=1;
      const out=run({'LOOKS.BIN':bad});
      assert.deepEqual(importedLuts.get(out.sd[0]),importedLuts.get(sd[0]));
      assert.equal(out.m.mem.ld8(0xaf1b7f02),0);
      assert.notDeepEqual(pixels(),tile);
    }
    const simple=run({'LOOKS.BIN':full.subarray(0,1632)});
    assert.deepEqual(importedLuts.get(simple.sd[0]),importedLuts.get(sd[0]));
  });
  await t.test('bad sizes, CRC, selections, record values and slot maps never publish',()=>{
    const omCard=card();
    assert.deepEqual(run({}).loaded,none);
    for(const filename of ['LOOKS.BIN','PHYS.BIN']){
      const v=omCard[filename];
      const corrupt=Buffer.from(v);corrupt[32]^=1;
      for(const bad of [v.subarray(1),corrupt,Buffer.concat([v,Buffer.alloc(1)]),Buffer.alloc(25000)])
        assert.deepEqual(run({...omCard,[filename]:bad}).loaded,none);
    }
    for(const offset of [16,32+36,32+40,32+19*64+63]){
      const b=Buffer.from(omCard['LOOKS.BIN']);b[offset]=30;refresh(b);
      assert.deepEqual(run({...omCard,'LOOKS.BIN':b}).loaded,none);
    }
    for(const map of ['01 02','01 02 03 04 05 00','01 02 21 04 05 06','01 02 03 04 05 06\n!'])
      assert.deepEqual(run({...omCard,'SLOTS.TXT':Buffer.from(map)}).loaded,none);
  });
  await t.test('missing, oversized, mismatched or malformed Y33 leaves just its own ART slot intact',()=>{
    const omCard=card(),y=omCard['P02.Y33'];
    const expected=[true,true,false,true,true,true];
    for(const value of [null,y.subarray(1),Buffer.concat([y,Buffer.alloc(1)]),omCard['P01.Y33']])
      assert.deepEqual(run({...omCard,'P02.Y33':value}).loaded,expected);
    for(const offset of [20,64]){
      const bad=Buffer.from(y);bad.writeUInt16LE(65535,offset);
      const header=Buffer.from(omCard['PHYS.BIN']);
      header.writeUInt32LE(crc32(bad),32+2*64+40);refresh(header);
      assert.deepEqual(run({...omCard,'P02.Y33':bad,'PHYS.BIN':header}).loaded,expected);
    }
  });
});
