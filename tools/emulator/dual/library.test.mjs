import assert from 'node:assert/strict';
import {test} from 'node:test';
import {mkdtempSync,readFileSync,rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {buildEp1} from '../../../firmware/ep1.mjs';
import {library,libraryOps} from '../../../firmware/src/ep1/library.mjs';
import {still} from '../../../firmware/src/ep1/still-film.mjs';
import {applicationProbe} from './boot.mjs';
import {scenarios} from './scenarios.mjs';
import {loadCore,readBuiltFirmware,readFirmware,sha256} from './firmware.mjs';
import {ui,readCard,importedLuts} from './ui.mjs';
import {machine,B0} from './ui-core.mjs';
import {lcd} from './lcd.mjs';
import {tone} from './tone.mjs';
import {loadUiLanguage} from './language.mjs';
import {selectedExif} from './exif.mjs';

const {EP1_V26:stock,OM3_EMU,OM3_TOOLCHAIN}=process.env;
const native={skip:!stock||!OM3_EMU||!OM3_TOOLCHAIN};
const rolls=Array.from({length:20},(_,i)=>i+1);
const card=Object.fromEntries(['LOOKS.BIN','PHYS.BIN',...rolls.filter(n=>n!==15)
  .map(n=>'P'+String(n-1).padStart(2,'0')+'.Y33')].map(file=>[file,
  readFileSync(new URL('../../../card/standard/'+file,import.meta.url))]));
const names=rolls.map(n=>card['LOOKS.BIN'].toString('ascii',1312+16*(n-1),1312+16*n).split('\0')[0]);

test('library refuses occupied RAM, code and changed MODE layout',{skip:!stock},()=>{
  const {blocks}=readFirmware(stock);
  for(const addr of [0x6f2d4e24,0x6f1b7fa0,0x6f5e3fff,library.entry,library.counters]){
    blocks[0][addr-B0]^=1;
    assert.throws(()=>libraryOps(blocks,()=>Buffer.alloc(2400)),/Occupied|settings layout/);
    blocks[0][addr-B0]^=1;
  }
});

test('E068 Fn roll library, actual menu dispatcher and single-file validation',native,async t=>{
  const root=mkdtempSync(join(tmpdir(),'e068-library-'));
  t.after(()=>rmSync(root,{recursive:true,force:true}));
  const build=await buildEp1({stock,out:join(root,'fw'),version:'test',sourceHash:'a'.repeat(64)});
  const fw=await readBuiltFirmware(build.image,build.proof),core=await loadCore();
  const seed={blocks:fw.blocks,core,omCard:card,language:'zh-CN'};
  const run=async(keys,extra={})=>{
    const r=await ui({...seed,keys,...extra});
    assert.equal(r.partial.status,'passed',r.reason);
    return r;
  };
  await t.test('loaded code, MODE bounds and scratch match reset-time memory',async()=>{
    const boot=await applicationProbe({...fw,core,...scenarios.camera});
    assert.equal(core.mem.ld32(0x601963fc),0x138885d4);
    assert.equal(core.mem.ld32(0x60196400),0x601d5adc);
    assert.equal(core.mem.ld32(0x601da7f4),0);
    assert.equal(core.mem.ld32(0x601da7f8),0);
    assert.ok(!boot.flashReads.some(r=>Number(r.destination)<library.tiles+20*4096 &&
      Number(r.destination)+r.length>library.tiles));
    for(const a of [library.entry,library.counters]){
      const op=build.proof.ops.find(o=>Number(o.offset)+B0===a);
      assert.equal(Buffer.from(core.mem.dbgRead(a,op.new.length/2)).toString('hex'),op.new);
    }
  });
  await t.test('20 previews stay off SD, exact counters and names wrap both ways',async()=>{
    const shots=new Set();
    for(const n of rolls){
      const keys=['fn',...Array(n-1).fill(n%2?'right':'main+1')];
      const r=await run(keys);
      assert.equal(r.state.roll,n);
      assert.equal(r.state.rollName,names[n-1]);
      assert.equal(r.entry.cardReads,undefined);
      assert.deepEqual(r.savedRoll,[0,0]);
      const g=await lcd({...seed,options:r.options,state:r.state,fn:true});
      assert.equal(g.name,names[n-1],g.reason);
      assert.equal(g.trace.commands[0].glyphs,names[n-1].length);
      assert.deepEqual(g.trace.filmBox,['title','rail','previous','current','next','count','hint']);
      shots.add(sha256(g.rgba));
    }
    assert.equal(shots.size,20);
    for(const k of ['right','main+1','sub+1','down'])assert.equal((await run(['fn',k])).state.roll,2);
    for(const k of ['left','main-1','sub-1','up'])assert.equal((await run(['fn',k])).state.roll,20);
    assert.equal((await run(['fn',...Array(20).fill('right')])).state.roll,1);
  });
  await t.test('all 20 rolls give the same LUT as direct import on a color slot',async()=>{
    for(const n of rolls){
      const r=await run(['fn',...Array(n-1).fill('right'),'ok']);
      const slot=r.state.selected-7;
      assert.ok([0,2,3,5].includes(slot));
      assert.ok([70,71,72,73].includes(r.artCode));
      assert.equal(r.entry.installed,n);
      assert.equal(r.entry.cardReads??0,n===15?0:1);
      assert.equal(r.state.name,names[n-1]);
      assert.equal(r.sd[slot].roll,n);
      assert.equal(tone({...seed,sd:r.sd}).slots[slot].name,names[n-1]);
      assert.equal(selectedExif(core,r.state,r.artCode).status,'passed');
      const m=machine(seed);
      loadUiLanguage(m.mem,fw.blocks[1],'zh-CN');
      const mapped=readCard(m,[],{...card,'SLOTS.TXT':Buffer.from(String(n).padStart(2,'0')+' 02 03 04 05 06')});
      assert.deepEqual(importedLuts.get(r.sd[slot]),importedLuts.get(mapped[0]));
    }
  });
  await t.test('reopen, cancel, missing roll and corrupt physical file preserve the last selection',async()=>{
    const keys=['fn','right','ok','fn'];
    for(const [key,n] of [['left',1],['main-1',1],['right',3],['main+1',3]])
      assert.equal((await run([...keys,key])).state.roll,n);
    const back=await run([...keys,'left','menu']);
    assert.equal(back.state.name,names[1]);
    assert.equal(back.entry.cardReads,undefined);
    const halfPress=await run(['fn','right','right','shutter']);
    assert.equal(halfPress.entry.installed,3);
    assert.equal(halfPress.state.name,names[2]);
    assert.equal(halfPress.state.selected,10);
    assert.equal(tone({...seed,sd:halfPress.sd}).slots[3].name,names[2]);
    for(const broken of [undefined,card['P02.Y33'],Buffer.alloc(2)]){
      const r=await run(['fn','left','ok'],{omCard:{...card,'P19.Y33':broken}});
      assert.equal(r.entry.installed,undefined);
      assert.equal(r.state.name,names[0]);
      assert.deepEqual(r.savedRoll,[0,0]);
      assert.equal(tone({...seed,sd:r.sd}).slots[5].name,names[5]);
    }
  });
  await t.test('same-slot failure preserves the LUT, texture and settings, English EXIF follows a successful swap',async()=>{
    const keys=['fn','ok','fn',...Array(8).fill('right'),'ok'];
    const baseline=await run(['fn','ok']);
    const texture=()=>[sha256(Buffer.from(core.mem.dbgRead(still.params,4096))),
      sha256(Buffer.from(core.mem.dbgRead(still.tiles,16384)))];
    const original=texture();
    const bad=await run(keys,{omCard:{...card,'P08.Y33':card['P00.Y33']}});
    assert.equal(bad.entry.installed,undefined);
    assert.equal(bad.state.name,names[0]);
    assert.deepEqual(bad.savedRoll,baseline.savedRoll);
    assert.deepEqual(importedLuts.get(bad.sd[0]),importedLuts.get(baseline.sd[0]));
    assert.deepEqual(texture(),original);
    const good=await run(keys,{language:undefined});
    assert.equal(good.entry.installed,9);
    assert.notDeepEqual(texture(),original);
    const exif=selectedExif(core,good.state,good.artCode);
    assert.equal(exif.jpeg,names[8]);
    assert.equal(exif.orf,names[8]);
  });
  await t.test('OM-3 unified long-press OK toggles ON/OFF with B&W visual feedback and remembered stock mode',async()=>{
    const pixel=(g,x,y)=>Array.from(g.rgba.subarray(4*(g.width*(y*3+1)+(x*3+1)),4*(g.width*(y*3+1)+(x*3+1))+3));
    // From film mode (7), Film Box opens ON (color) and long-press OK switches OFF to default Natural (2) + B&W rail.
    const openedOn=await run(['fn']);
    assert.equal(openedOn.state.off,false);
    assert.equal(openedOn.state.roll,1);
    const toggledOff=await run(['fn','ok_hold']);
    assert.equal(toggledOff.state.off,true);
    assert.equal(toggledOff.state.cursor,2);
    assert.equal(toggledOff.state.roll,1);
    const gOn=await lcd({...seed,options:openedOn.options,state:openedOn.state,fn:true});
    const gOff=await lcd({...seed,options:toggledOff.options,state:toggledOff.state,fn:true});
    assert.deepEqual(gOn.trace.filmBox,['title','rail','previous','current','next','count','hint']);
    assert.deepEqual(gOff.trace.filmBox,['title','rail','previous','current','next','count','hint']);
    assert.notDeepEqual(sha256(gOn.rgba),sha256(gOff.rgba));
    // Leica red pointer (x=3,y=116) is vivid red when ON and neutral grayscale when OFF.
    const pOn=pixel(gOn,3,116), pOff=pixel(gOff,3,116);
    assert.ok(pOn[0]>200 && pOn[1]<20,'Expected red pointer when ON');
    assert.ok(Math.abs(pOff[0]-pOff[1])<=2 && Math.abs(pOff[1]-pOff[2])<=2,'Expected monochrome pointer when OFF');
    // Confirming while OFF exits in stock mode 2 with zero SD reads.
    const closedOff=await run(['fn','ok_hold','ok']);
    assert.equal(closedOff.state.screen,'live');
    assert.equal(closedOff.state.selected,2);
    assert.equal(closedOff.entry.cardReads,undefined);
    // Double long-press toggles ON -> OFF -> ON and returns to film mode.
    const doubleToggle=await run(['fn','ok_hold','right','ok_hold','ok']);
    assert.equal(doubleToggle.state.selected,9);
    assert.equal(doubleToggle.entry.installed,2);
    // Opening from stock mode (1 = Vivid) starts OFF (preserves Vivid), browsing + short OK stays Vivid.
    const fromStock=await run(['fn','right'],{initialMode:1});
    assert.equal(fromStock.state.off,true);
    assert.equal(fromStock.state.cursor,1);
    assert.equal(fromStock.state.roll,2);
    const stayStock=await run(['fn','right','ok'],{initialMode:1});
    assert.equal(stayStock.state.selected,1);
    assert.equal(stayStock.entry.cardReads,undefined);
    // Long-press OK from stock mode turns ON immediately and commits the hovered roll.
    const enableFromStock=await run(['fn','left','ok_hold','ok'],{initialMode:2});
    assert.equal(enableFromStock.state.selected,12);
    assert.equal(enableFromStock.entry.installed,20);
    // From ART6 (12), toggling OFF switches immediately to Natural (2) and stays Natural
    // on OK, second Fn press, shutter, or MENU exit (never snaps back to ART6!).
    for(const exitKey of ['ok','fn_close','shutter','menu']){
      const fromArt6=await run(['fn','fn_stray_up','ok_hold',exitKey],{initialMode:12});
      assert.equal(fromArt6.state.screen,'live');
      assert.equal(fromArt6.state.selected,2,'Expected Natural (2) after OFF toggle + '+exitKey);
    }
    // Stray opening Fn release stays open; second Fn press+release closes & commits cleanly.
    const stayOpen=await run(['fn','fn_stray_up','right']);
    assert.equal(stayOpen.state.screen,'pictureMode');
    assert.equal(stayOpen.state.roll,2);
    const fnClosed=await run(['fn','right','fn_close']);
    assert.equal(fnClosed.state.screen,'live');
    assert.equal(fnClosed.state.selected,9);
    assert.equal(fnClosed.entry.installed,2);
    // Cancelling with MENU without toggling restores original film mode.
    const cancelled=await run(['fn','right','menu'],{initialMode:12});
    assert.equal(cancelled.state.selected,12);
  });
  await t.test('MODE record replay, foreign data, changed bank, standard mode and mixed card',async()=>{
    const r=await run(['fn','left','ok_hold','ok'],{initialMode:2});
    const {savedRoll}=r;
    assert.ok(savedRoll[0] && savedRoll[1]);
    for(const initialMode of [2,12]){
      const restored=await run(['fn'],{initialMode,savedRoll});
      assert.equal(restored.sd[5].roll,20);
      assert.equal(restored.state.roll,20);
      assert.equal(restored.state.off,initialMode<7);
      assert.equal((await run(['fn','menu'],{initialMode,savedRoll})).state.selected,initialMode);
    }
    for(const pair of [[savedRoll[0]^1,savedRoll[1]],[savedRoll[0],savedRoll[1]^1],[0,23],[0x12345678,42]]){
      const reboot=await run(['fn'],{savedRoll:pair});
      assert.equal(reboot.state.roll,1);
      if(pair[0]!==savedRoll[0])assert.deepEqual((await run(['fn','right','ok'],{savedRoll:pair})).savedRoll,pair);
    }
    const mixed=await run(['fn','right'],{looks:[Buffer.alloc(10)]});
    assert.equal(mixed.state.roll,undefined);
    assert.equal(mixed.state.cursor,8);
    const fnPm=await run(['fn','right'],{fnAssignment:174});
    assert.equal(fnPm.state.roll,undefined);
    assert.equal(fnPm.state.off,undefined);
    assert.equal(fnPm.state.cursor,8);
    assert.equal((await run(['ok','right'])).state.roll,undefined);
    assert.equal((await run(['fn','right'],{omCard:{}})).state.cursor,8);
  });
});
