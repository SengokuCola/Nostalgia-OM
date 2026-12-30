import {test} from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,rmSync,writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {FILM8,filmBoxArt,filmBoxOps} from '../../../firmware/src/ep1/film-box.mjs';
import {buildEp1} from '../../../firmware/ep1.mjs';
import {loadCore,readBuiltFirmware,readFirmware,sha256} from './firmware.mjs';
import {filmAtlas,boundedBitmap} from './film-box.mjs';
import {applicationProbe} from './boot.mjs';
import {physicalMenu} from './scenarios.mjs';
import {lcd,paintGlyph} from './lcd.mjs';
import {machine} from './ui-core.mjs';
import {ui} from './ui.mjs';

const {EP1_V26:stock,OM3_EMU,OM3_TOOLCHAIN}=process.env;
const native={skip:!stock||!OM3_EMU||!OM3_TOOLCHAIN};
const roles=['title','rail','previous','current','next','count'];
const offset=0x6f334400-0x6f191420;

test('E068 scanlines may share a byte but never share a run',()=>{
  const g={pointer:0,x:0,y:0,w:3,h:2};
  const pixels=[];
  // Two length-3 runs in one byte. 4+2 also sums to six but overruns row 1.
  const draw=token=>paintGlyph(g,i=>[1,32,0,1,token][i],[1,2],(x,y,w,h,c)=>pixels.push(c));
  draw(0x62);
  assert.deepEqual(pixels,[1,1,1,2,2,2]);
  assert.throws(()=>draw(0x53),/crosses a scanline/);
});

test('E068 atlas has 12 distinct covers and bounded graphics streams',()=>{
  const art=filmBoxArt('EP1 LAB'), block=Buffer.concat([Buffer.alloc(offset),art]);
  assert.ok(art.length<=0x4000);
  assert.deepEqual(art,filmBoxArt('EP1 LAB'));
  assert.notDeepEqual(art,filmBoxArt('TEST 01'));
  const list=filmAtlas(block), all=[...list.values()].flat();
  assert.equal(all.filter(job=>job.role==='title').length,3);
  const hashes=new Set();
  for(const [pointer,records] of list) {
    const item={pointer,...records[0]};
    if(item.indexed){
      if(item.role==='current')hashes.add(pointer);
      continue;
    }
    const read=boundedBitmap(item,a=>art[a-0xaf334400]);
    assert.throws(()=>read(item.end),/overflow/);
    const pixels=[];
    paintGlyph(item,read,item.colors,(_x,_y,_w,_h,c)=>pixels.push(c));
    assert.equal(pixels.length,item.w*item.h);
    assert.ok(pixels.every(c=>c>=1&&c<=15));
  }
  assert.equal(hashes.size,12);
  block.writeUInt32LE(0xaf33a000,offset+20);
  assert.throws(()=>filmAtlas(block),/descriptor/);
});

test('E068 guards both the old layout and the whole OE0 reserve',{skip:!stock},()=>{
  const code=readFirmware(stock).blocks[0];
  assert.equal(filmAtlas(code),null);
  code[offset+0x5bff]=0;
  assert.throws(()=>filmBoxOps(code),/already in use/);
  code[offset+0x5bff]=255;
  code[0x6f332812-0x6f191420]^=1;
  assert.throws(()=>filmBoxOps(code),/resource table/);
});

async function fixture(t){
  const root=mkdtempSync(join(tmpdir(),'ep1-film-'));
  t.after(()=>rmSync(root,{recursive:true,force:true}));
  const patches=join(root,'patches.json');
  const config=JSON.stringify({base:'2.6',filmBox:true,mode2Label:'EP1 LAB',chineseMenus:true,ops:[]});
  writeFileSync(patches,config);
  const built=await buildEp1({stock,patches,out:join(root,'image'),version:'test',sourceHash:sha256(config)});
  assert.equal(built.build.filmBox,true);
  return {...await readBuiltFirmware(built.image,built.proof),core:await loadCore()};
}

test('shared value label stays intact outside the Fn 174 screen and known rear LCD pages',native,async t=>{
  const fw=await fixture(t);
  const {run,mem}=machine(fw);
  for(const [element,item,rows,page,id] of [
    [0x6f332a38,174,2,0x1201,117],[0x6f332a50,174,2,0x1201,117],[FILM8.valElem,171,2,0x1201,117],
    [FILM8.valElem,174,13,0x1201,117],[FILM8.valElem,174,2,0x1101,117],[FILM8.valElem,174,2,0x1202,91],
  ]){
    let labels=0;
    mem.st16(0x60244c16,item);
    mem.st32(0x6f477c54,rows);
    run('shared call guard',0x6f373d11,{start:0x6f373d11,end:0x6f373d18,d0:page,d1:id,a2:element,handlers:{
      0x6f37e7c9:['original label',0xf0,24,(a,b)=>{assert.deepEqual([a,b],[page,id]);labels++;return 0}],
      0x6f200057:()=>assert.fail('Unexpected display lookup'),
    }});
    assert.equal(labels,1);
  }
});

test('Fn executes the new graphics path on dial changes, plain OK stays stock and overlay resumes',native,async t=>{
  const fw=await fixture(t);
  const shots=new Set();
  for(const language of ['zh-CN','zh-TW','en','ja']){
    const menu=await ui({...fw,language,keys:['fn','main+1','main+1']});
    assert.equal(menu.partial.status,'passed',menu.reason);
    assert.equal(menu.state.cursor,9);
    const out=await lcd({...fw,language,options:menu.options,state:menu.state,fn:menu.entry.fnPostedOK});
    assert.deepEqual(out.trace?.filmBox,roles,out.reason);
    shots.add(sha256(out.rgba));
  }
  assert.equal(shots.size,4);
  const plain=await ui({...fw,keys:['ok']});
  const screen=await lcd({...fw,options:plain.options,state:plain.state,fn:plain.entry.fnPostedOK});
  assert.ok(screen.rgba,screen.reason);
  assert.equal(screen.trace.filmBox,undefined);
  const after=await ui({...fw,language:'zh-TW',keys:['fn','main-1','main+1','ok']});
  assert.equal(after.state.screen,'live');
  assert.equal(after.state.selected,7);
  assert.ok(after.overlay.enabled && after.overlay.peaking && after.overlay.zebra);
});

test('from reset, the actual Fn picker draws all twelve choices on alternating pages and clears them on OK',native,async t=>{
  const fw=await fixture(t);
  const play=(language,keys,fnAssignment=175)=>applicationProbe({...fw,language,...physicalMenu(keys),fnAssignment});
  const stockPm=await play('zh-CN',['left','left'],174);
  assert.equal(stockPm.guiQueue.pictureMode?.open,true,stockPm.reason);
  assert.equal(stockPm.display.filmBox,undefined);
  const entered=await play('zh-TW',['left','left']);
  assert.equal(entered.guiQueue.pictureMode?.open,true,entered.reason);
  assert.equal(entered.guiQueue.pictureMode.value,12);
  assert.deepEqual(entered.display.filmBox.slice(-6).map(item=>item.role),roles);
  assert.equal(entered.display.filmBox.at(-1).mode,12);
  const all=await play('zh-CN',[...Array(12).fill('right'),'ok']);
  const state=all.guiQueue.pictureMode;
  assert.equal(state?.open,false,all.reason);
  assert.equal(state.value,state.before);
  const order=[3,4,5,6,7,8,9,10,11,12,1,2];
  assert.deepEqual(state.writes.map(w=>w.value),order);
  const actual=[];
  const jobs=all.display.filmBox;
  for(let i=0;i<jobs.length;i+=6){
    const group=jobs.slice(i,i+6);
    assert.deepEqual(group.map(j=>j.role),roles);
    assert.equal(new Set(group.filter(j=>['title','count'].includes(j.role)).map(j=>j.page)).size,1);
    assert.equal(group[3].mode,group[5].mode);
    if(actual.at(-1)!==group[3].mode)actual.push(group[3].mode);
  }
  assert.deepEqual(actual,[2,...order]);
  assert.equal(new Set(jobs.filter(j=>['title','count'].includes(j.role)).map(j=>j.page)).size,2);
  assert.notEqual(entered.display.filmBox[0].pointer,jobs[0].pointer);
  const unchanged=await play('zh-CN',['ok']);
  assert.equal(unchanged.guiQueue.pictureMode.open,false);
  assert.deepEqual(unchanged.guiQueue.pictureMode.writes,[]);
  const pixel=(shot,x,y)=>Array.from(shot.overlay.rgba.subarray(4*(320*y+x),4*(320*y+x)+3));
  // Active OM-3 off-white card (#ececef -> YCbCr 236,128,128) and Leica red pointer (#e2001a -> Y=71,Cb=97,Cr=239).
  assert.deepEqual(pixel(entered,16,86),[236,236,236]);
  assert.ok(pixel(entered,3,116)[0]>215 && pixel(entered,3,116)[1]<15);
  for (const closed of [unchanged,all]){
    assert.notDeepEqual(pixel(closed,16,86),pixel(entered,16,86));
    assert.notDeepEqual(pixel(closed,3,116),pixel(entered,3,116));
  }
});
