import {test} from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,rmSync,readFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {buildEp1} from '../../../firmware/ep1.mjs';
import {loadCore,readBuiltFirmware,readFirmware,sha256} from './firmware.mjs';
import {machine} from './ui-core.mjs';
import {applicationProbe} from './boot.mjs';
import {scenarios} from './scenarios.mjs';
import {paintGlyph} from './lcd.mjs';
import {loupe} from '../../../firmware/src/ep1/loupe.mjs';

const {EP1_V26:stock,OM3_EMU,OM3_TOOLCHAIN}=process.env;
const LEFT=79, ZOOM=252, NEXT=0x6f394534, PREVIOUS=0x6f39445d;

function exercise(fw,zoom) {
  const {mem:{st32,ld16},cpu:{R},u32,run}=machine(fw);
  // Only supply PRM backing storage. Let the firmware index its own option
  // descriptors and condition maps, including any relocated payloads.
  for(let i=0;i<4096;i++)st32(0x60192118+8*i,0x60100000+128*i);
  run('index menu items',0x6f39bb98,{mask:0xb0,frame:12});
  run('index menu conditions',0x6f396e0f,{mask:0xb0,frame:12});
  const table=run('find left assignment',0x6f39c268,{d0:LEFT,frame:0}).a0;
  const options=[424,426,2,24,418,429];
  if(zoom)options.push(ZOOM);
  assert.equal(ld16(table+14),2);
  assert.equal(ld16(table+12),options.length*2);
  assert.deepEqual(options.map((_,i)=>ld16(u32(table+4)+2*i)),options);

  const set=(d0,d1)=>run('setInfo',0x6f34ca65,{d0,d1,mask:0xe0,frame:16});
  const get=d0=>run('getInfo',0x6f34ca1e,{d0,mask:0xc0,frame:12}).d0;
  const writes=[];
  const handlers={0x6f34ca65:()=>{if(R[0]===LEFT)writes.push(R[1]);}};
  const move=addr=>run('cycle left assignment',addr,{d0:LEFT,mask:0xf0,frame:92,handlers}).d0;
  set(71,174); // Fn remains assigned to Picture Mode.
  set(34,3);
  for(const variant of [0,1]) {
    // Info65 selects exactly one of 424 and 426. All other options must
    // survive a round trip in both directions.
    const first=variant?426:424;
    const cycle=[2,24,418,429];
    if(zoom)cycle.push(ZOOM);
    set(65,variant);
    set(251,0);
    set(256,0);
    set(415,1);
    set(LEFT,first);
    writes.length=0;
    const expected=[...cycle,first,...cycle.toReversed(),first];
    for(const [i,value] of expected.entries()) {
      assert.equal(move(i<=cycle.length?NEXT:PREVIOUS),value);
      assert.equal(get(LEFT),value);
      assert.equal(ld16(u32(0x60192118+8*0x869)),value); // PRM 0x8692
    }
    assert.deepEqual(writes,expected);
    assert.equal(get(71),174);

    // Leave the last choice selected. A disabled row must neither loop
    // indefinitely nor change that binding in any of the three branches.
    const last=cycle.at(-1);
    assert.equal(move(PREVIOUS),last);
    set(415,0);
    writes.length=0;
    for(const [mode,flag] of [[0,0],[1,0],[1,1]]) {
      set(251,mode);
      set(256,flag);
      assert.equal(move(NEXT),128);
      assert.equal(move(PREVIOUS),128);
      assert.equal(get(LEFT),last);
    }
    assert.deepEqual(writes,[]);
  }

  // op 88 maps a setting value to the picker icon, caption, help and
  // current-value label. Read the lists through their actual pointers.
  return [0x6f42a3a8,0x6f42a3c0,0x6f42a3d8,0x6f3fc548].map(addr=>{
    assert.equal(ld16(addr+2),88);
    assert.equal(ld16(addr+10),LEFT);
    const list=u32(addr+20), count=ld16(addr+12);
    assert.ok(count>0 && count<=12);
    return Array.from({length:count},(_,i)=>[ld16(list+4*i),ld16(list+4*i+2)]);
  });
}

test('E068 2.6 left assignment adds focus zoom and retains the five visible choices',{
  skip:!stock||!OM3_EMU||!OM3_TOOLCHAIN,
},async t=>{
  const core=await loadCore();
  const original=exercise({...readFirmware(stock),core},false);
  const root=mkdtempSync(join(tmpdir(),'ep1-zoom-assignment-'));
  t.after(()=>rmSync(root,{recursive:true,force:true}));
  // Exercise the shipping Fn default as well as the Left assignment.
  const config=readFileSync(new URL('../../../firmware/src/ep1/patches.json',import.meta.url));
  const built=await buildEp1({stock,out:join(root,'image'),version:'test',sourceHash:sha256(config)});
  assert.equal(built.build.focusZoom,true);
  const fw={...await readBuiltFirmware(built.image,built.proof),core,language:'zh-CN'};
  const patched=exercise(fw,true);
  for(const [i,id] of [1594,1592,1593].entries()) {
    assert.deepEqual(patched[i].filter(([v])=>v===ZOOM),[[ZOOM,id]]);
    assert.deepEqual(patched[i],original[i].map(([v,e])=>[v===362?ZOOM:v,e]));
  }
  assert.deepEqual(patched[3],[...original[3],[ZOOM,494]]);

  await t.test('native INFO, INFO, OK and the assigned shortcut request the same crop',async()=>{
    const replay=async settings=>{
      const r=await applicationProbe({...fw,...settings});
      assert.equal(r.reason,'Instruction limit',r.reason);
      assert.equal(r.guiQueue.zoom.switches.length,settings.zoom.keys.length);
      assert.equal(r.guiQueue.zoom.binding,settings.zoom.assign?252:424);
      assert.equal(r.interrupts[4],r.sequence.viewChanges.length);
      return r;
    };
    const native=await replay({...scenarios.zoom,limit:53_500_000,
      zoom:{keys:['info','info','ok'],ratio:7,assign:false}});
    const seven=await replay(scenarios.zoom),ten=await replay(scenarios.zoom10);
    assert.equal(core.mem.ld8(0x601d5a16),8); // live Info 40
    const savedInfo=core.mem.ld32(0x60192118+8*0x8b5)>>>0;
    assert.equal(savedInfo,0x601da994);
    assert.equal(core.mem.ld32(savedInfo+40*4),1); // saved page stays at normal view
    assert.deepEqual(seven.guiQueue.zoom.window,native.guiQueue.zoom.window);
    assert.deepEqual(seven.overlay.rgba,native.overlay.rgba);
    for(const [r,scale,crop] of [[seven,0xb8,0x20073d],[ten,0x80,0x160797]]){
      assert.deepEqual(r.sequence.viewChanges,['0x0001011f']);
      assert.deepEqual(r.guiQueue.zoom.scale,[0x628,scale]);
      assert.deepEqual(r.guiQueue.zoom.window,[0x4a002f,crop]);
      assert.ok(r.guiQueue.events.every(e=>e.dispatch));
      // The 20px loupe has a yellow index and a separate white rim.
      const rgb=(x,y)=>Array.from(r.overlay.rgba.slice(4*(320*y+x),4*(320*y+x)+3));
      assert.deepEqual(rgb(15,215),[248,240,0]);
      assert.deepEqual(rgb(8,222),[254,254,254]);
    }
    const closed=await replay(scenarios.zoomExit);
    assert.deepEqual(closed.sequence.viewChanges,['0x0001011f','0x00010141']);
    assert.deepEqual(closed.guiQueue.zoom.scale,[0x628,0xb8,0x628]);
    assert.deepEqual(closed.guiQueue.zoom.window,[0x4a002f,0x20073d,0x200779,0x20073d,0x4a002f]);
    assert.equal(core.mem.ld8(0x601d5a16),1); // restored Info 40
    assert.equal(core.mem.ld8(0x601dc23b),0); // Info 252
  });

  // Check what the next physical key actually does. Registers indicating
  // 1x are insufficient: the green-frame table uses the same crop.
  const live=(keys,assist=false,ratio=7,assign=true)=>applicationProbe({
    ...fw,...scenarios.zoom,zoom:{keys,assign,ratio,assist},limit:42_000_000+keys.length*4_300_000,
  });
  const green=r=>{
    const data=r.overlay.rgba;
    let count=0;
    for(let i=0;i<data.length;i+=4)if(data[i+1]>140 && data[i]<90 && data[i+2]<90)count++;
    return count;
  };
  for(const [assist,table,ratio] of [[false,'0x6f4b2218',7],[true,'0x6f4b28a8',7],['busy','0x6f4b2598',10]]){
    await t.test('zoom exit restores the control panel and Film Box from '+table,async()=>{
      for(const key of ['ok','fn']){
        const r=await live(['left','ok',key],assist,ratio);
        const {events,zoom}=r.guiQueue;
        assert.equal(r.reason,'Instruction limit',r.reason);
        assert.equal(events[2].table,table);
        if(assist){
          assert.ok(zoom.assistAt);
          assert.equal(events[2].handler,'0x6f3c9480');
          assert.equal(events[3].table,'0x6f4b1988');
        }else assert.equal(events[3].handler,'0x6f3c7f88');
        assert.deepEqual(zoom.views,[[1,0],[8,0],[8,1],[8,0],[1,0]]);
        assert.deepEqual(zoom.scale,[0x628,ratio===7?0xb8:0x80,0x628]);
        assert.equal(events[4].table,'0x6f4b1988');
        assert.deepEqual(zoom.menus,[key==='ok'?'control':'pictureMode']);
        if(key==='fn'){
          assert.equal(events[4].binding,175);
          assert.equal(r.display.filmBox.at(-1).role,'count');
        }
      }
    });
  }
  await t.test('no residual frame, repeatable zoom and independent native INFO behavior',async()=>{
    const quit=await live(['left','ok'],true);
    assert.equal(green(quit),0);
    const twice=await live(['left','ok','left','ok','fn']);
    assert.deepEqual(twice.guiQueue.zoom.scale,[0x628,0xb8,0x628,0xb8,0x628]);
    assert.deepEqual(twice.guiQueue.zoom.menus,['pictureMode']);
    const manual=await live(['info','info','ok','ok']);
    assert.deepEqual(manual.guiQueue.zoom.views.at(-1),[8,0]);
    assert.ok(green(manual)>0);
    const recovery=await live(['info','info','fn']);
    assert.deepEqual(recovery.guiQueue.zoom.views,[[1,0],[8,0],[1,0]]);
    assert.deepEqual(recovery.guiQueue.zoom.menus,['pictureMode']);
    const unassigned=await live(['info','info','fn'],false,7,false);
    assert.deepEqual(unassigned.guiQueue.zoom.views.at(-1),[8,0]);
    assert.deepEqual(unassigned.guiQueue.zoom.menus,[]);
  });
});

test('zoom cells have row-bounded runs and leave the two overlapping columns clear',()=>{
  for(const bytes of loupe()){
    paintGlyph({pointer:0,x:0,y:0,w:16,h:20},i=>bytes[i],[0,1,2,3],
      (x,y,w,h,c)=>{ if(x>=10)assert.equal(c,0); });
  }
});
