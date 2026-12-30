import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,readFileSync,rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {crc32} from 'node:zlib';
import {buildEp1,checkResidentOps,residentOE0} from '../../../firmware/ep1.mjs';
import {applicationProbe} from './boot.mjs';
import {scenarios} from './scenarios.mjs';
import {stillFilmOps,still} from '../../../firmware/src/ep1/still-film.mjs';
import {loadCore,readBuiltFirmware,readFirmware} from './firmware.mjs';
import {machine,B0} from './ui-core.mjs';
import {loadUiLanguage} from './language.mjs';
import {readCard,importedLuts} from './ui.mjs';

const {EP1_V26:stock,OM3_TOOLCHAIN,OM3_EMU}=process.env;
const native={skip:!stock||!OM3_TOOLCHAIN||!OM3_EMU};
const file=name=>readFileSync(new URL('../../../card/standard/'+name,import.meta.url));
const card=()=>Object.fromEntries(['LOOKS.BIN','PHYS.BIN',...Array.from({length:6},(_,i)=>'P0'+i+'.Y33')]
  .map(k=>[k,file(k)]));
const image=0xa1c0d260,ctx=0x60110000,cancel=0x60120000,obj=0x60170000;
const codes=[70,69,71,72,74,73];
function configure(update){
  const files=card(), y=files['P00.Y33'], p=files['PHYS.BIN'];
  update(y);
  p.writeUInt32LE(crc32(y),72);
  p.writeUInt32LE(crc32(p.subarray(12)),8);
  return files;
}

test('E068 rejects the box06 missing sections and writes crossing a load boundary',()=>{
  const op=addr=>({block:0,offset:addr-B0,new:'1234'});
  for(const addr of [0x6f5d0000,0x6f5d1000,0x6f5d8000,0x6f5cc82b,0x6f4be84f])
    assert.throws(()=>checkResidentOps([op(addr)]),/outside loaded OE0/);
  checkResidentOps([op(0x6f5cc82a),op(0x6f349ffe),op(still.setup)]);
});

test('E068 still hooks refuse altered sites and occupied code or scratch',native,()=>{
  const {blocks}=readFirmware(stock);
  for(const site of [0x6f56f9d7,0x6f56f75f,0x6f56fa62,still.setup,still.tiles,0x6f4f7fff,0x6f503fff]){
    blocks[0][site-B0]^=1;
    assert.throws(()=>stillFilmOps(blocks,()=>Buffer.alloc(2048)),/mismatch|occupied/);
    blocks[0][site-B0]^=1;
  }
});

test('BODY 2.6 still pipeline uses verified OM4H data only',native,async t=>{
  const root=mkdtempSync(join(tmpdir(),'ep1-still-'));
  t.after(()=>rmSync(root,{recursive:true,force:true}));
  const built=await buildEp1({stock,out:join(root,'image'),version:'test',sourceHash:'a'.repeat(64)});
  const fw=await readBuiltFirmware(built.image,built.proof),core=await loadCore();
  // Derive the fixture from the guest's flash transactions. A flat copy of
  // the BIN would allow a jump to uninitialized RAM to pass every test.
  const boot=await applicationProbe({...fw,core,...scenarios.camera,language:'zh-CN'});
  const loaded=Buffer.alloc(fw.blocks[0].length);
  for(const [lo,hi] of residentOE0){
    const read=boot.flashReads.find(r=>Number(r.destination)===lo+0x40000000);
    assert.equal(read?.backed,hi-lo);
    const data=Buffer.from(core.mem.dbgRead(lo,hi-lo));
    data.copy(loaded,lo-B0);
  }
  for(const op of built.proof.ops.filter(op=>op.block===0)){
    const at=Number(op.offset);
    assert.ok(loaded.subarray(at,at+op.new.length/2).equals(Buffer.from(op.new,'hex')),op.note);
  }
  const blocks=[loaded,...fw.blocks.slice(1)];
  await t.test('no card bypasses the importer, mounted card initializes all six rolls',()=>{
    const m=machine({blocks,core});
    loadUiLanguage(m.mem,blocks[1],'zh-CN');
    m.mem.st16(0x602090cc,0);
    m.run('unmounted',0x6f1b300c,{mask:0xf0,frame:20});
    assert.equal(m.mem.ld8(0xaf1b7f00),255);
    const sd=readCard(m,[],card());
    assert.ok(sd.every(s=>s.loaded));
    assert.equal(Buffer.from(importedLuts.get(sd[0])).subarray(706,716).toString(),'Portra 400');
    for(let i=0;i<6;i++)assert.equal(m.u32(still.params+4096*i),0x354d4c46);
  });
  function camera(files=card(),looks=[]){
    const m=machine({blocks,core,limit:40_000_000});
    const {mem,run,map}=m;
    loadUiLanguage(mem,blocks[1],'zh-CN');
    const sd=readCard(m,looks,files);
    mem.st32(obj+76,ctx);
    mem.st32(obj+4,cancel);
    mem.st16(ctx+28220,2); // native size table entry 2 = 160 x 120
    map(0x633e4a60,0x4000,0x1800000,'native vignette');
    const area=map(image-64,160*120*2+128,0x1900000,'still and guards');
    area.fill(0x5a);
    const pixels=area.subarray(64,-64);
    pixels.fill(128);
    function checkGuards(){
      assert.ok(area.subarray(0,64).every(x=>x===0x5a));
      assert.ok(area.subarray(-64).every(x=>x===0x5a));
    }
    const pass=(code,w=160,h=120)=>{
      mem.st16(ctx+28216,code);
      const status=run('spatial',still.setup+0x400,{a0:ctx,a1:cancel,d0:w,d1:h,mask:0xf0,frame:80}).d0;
      checkGuards();
      return status;
    };
    const capture=(code,extra={})=>{
      mem.st16(ctx+28216,code);
      const status=run('capture',0x6f56f8a3,{a0:obj,mask:0xf0,frame:48,handlers:{
        0x6f56f446:['development',0xf0,28,()=>0],
        0x6f1ecd84:['completion',0xa0,12,()=>0],
        0x6f56f682:['preview',0xf0,60,()=>0],...extra,
      }}).d0;
      checkGuards();
      return status;
    };
    return {...m,sd,pixels,pass,capture};
  }
  await t.test('3-channel dye-cloud grain, smooth envelope, and branchless clamping',()=>{
    const {mem,pixels,pass}=camera(configure(y=>{
      y[40]=0; y[41]=0; y[42]=240; y[43]=0;
      y.writeUInt16LE(256,18);
      for(let i=1984;i<18368;i+=4){
        y[i]=24; y[i+1]=8; y[i+2]=(256-10); y[i+3]=24; // +24 Y0/Y1, +8 Cb, -10 Cr (beyond old +-16 cap)
      }
    }));
    // Mid-grey gets full +24 Y grain + uncapped halation + chroma dye-cloud grain.
    pixels.fill(128);
    assert.equal(pass(70),0);
    assert.ok(pixels[0]>152 && pixels[2]>152);
    assert.ok(pixels[1]!==128 && pixels[3]!==128);
    // Extreme dark/bright pixels clamp cleanly inside [0..255] without wraparound.
    pixels.fill(0);
    assert.equal(pass(70),0);
    assert.ok(pixels[0]>=0 && pixels[0]<=32 && pixels[1]>=0 && pixels[3]>=0);
    // Pure white (Y=255, Cb=128, Cr=128) stays strictly neutral & clamped at 255.
    for(let i=0;i<pixels.length;i+=2){pixels[i]=255; pixels[i+1]=128;}
    assert.equal(pass(70),0);
    assert.deepEqual([...pixels.slice(0,4)],[255,128,255,128]);
    // Extreme out-of-gamut chroma stays bounded inside [0..255] without wraparound.
    pixels.fill(255);
    assert.equal(pass(70),0);
    assert.equal(pixels[1],255);
    assert.equal(pixels[3],255);
  });
  await t.test('all slot wheels, still routing, and per-shot grain phase',()=>{
    const {mem,run,trace,sd,pixels,capture,pass}=camera();
    for(const [slot,code] of codes.entries()){
      const lut=Buffer.from(importedLuts.get(sd[slot]));
      const wheel=mem.ld32(0x6f1b410c+44*slot)>>>0;
      if(slot===4)assert.equal(wheel,0);
      else assert.deepEqual(Buffer.from(mem.dbgRead(wheel,24)),lut.subarray(528,552));
      for(const id of [code,code+9]){
        assert.equal(pass(id),0);
        if(slot!==1 && slot!==4){
          for(const addr of [0x6f57212e,0x6f5725bd]){
            const result=run('JPEG selection',0,{start:addr,end:addr+7,d0:id});
            assert.equal(result.d0,1);
          }
          assert.equal(capture(id),0);
        }
      }
    }
    assert.equal(trace.standins.preview,8);
    pixels.fill(128);
    assert.equal(capture(70),0);
    const shot=pixels.slice();
    assert.ok(shot.some((v,i)=>!(i%2) && v!==128)); // luma dye-cloud grain active
    assert.ok(shot.some((v,i)=>(i%2) && v!==128));  // chroma dye-cloud grain & split-toning active
    assert.ok(shot.every((v,i)=>Math.abs(v-128)<=36));
    assert.notDeepEqual(shot.slice(0,64),shot.slice(256,320));
    pixels.fill(128);
    assert.equal(capture(70),0);
    assert.notDeepEqual(pixels,shot);
  });
  await t.test('isolated halation, split-toning, Eberhard adjacency, and chroma-to-luma density',()=>{
    // 1. Isolated halation + neutral split-toning (grain & Eberhard disabled)
    const {pixels,capture}=camera(configure(y=>{y[40]=0;y[41]=0;y.writeUInt16LE(0,18);}));
    for(let i=0;i<pixels.length;i+=2)if(i%320>=160)pixels[i]=255;
    assert.equal(capture(70),0);
    for(let y=0;y<120;y++){
      const row=pixels.subarray(320*y,320*y+320);
      const baseCb=row[1], baseCr=row[3];
      // Distant grey keeps exact Y=128 and uniform neutral split-toning
      assert.ok(row.subarray(0,32).every((v,i)=>!(i%2)?v===128:(i%4===1?v===baseCb:v===baseCr)));
      assert.ok(row[96]>128 && row[96]<row[158]); // 32px outside, neutral bloom
      assert.equal(row[97],baseCb);
      assert.equal(row[99],baseCr);
      assert.ok(row[159]>baseCr && row[157]<=baseCb); // near edge shifts warm/red
      assert.ok(row.subarray(160).every((v,i)=>v===(i%2?128:255))); // white core protected
    }
    // 2. Isolated 2D Eberhard developer adjacency boosts micro-contrast across step edge
    const eb=camera(configure(y=>{y[40]=12;y[41]=10;y[42]=0;y.writeUInt16LE(0,18);}));
    eb.pixels.fill(128);
    for(let y=0;y<120;y++)for(let x=0;x<160;x++)eb.pixels[2*(y*160+x)]=x<80?64:192;
    assert.equal(eb.pass(70),0);
    const darkFar=eb.pixels[2*(60*160+8)], darkEdge=eb.pixels[2*(60*160+78)];
    const brightEdge=eb.pixels[2*(60*160+82)], brightFar=eb.pixels[2*(60*160+152)];
    assert.equal(darkFar,64);
    assert.equal(brightFar,192);
    assert.ok(darkEdge<darkFar && brightEdge>brightFar);
    // 3. Chroma-to-luma optical density darkens saturated sky/blue without shifting neutral grey
    // Keep ebEdge=1 so buffered pass runs; flat Y=128 means dY_eb === 0 everywhere
    const ch2=camera(configure(y=>{y[40]=1;y[41]=0;y[42]=0;y.writeUInt16LE(0,18);
      y[18368+200*4]=(256-24);
    }));
    ch2.pixels.fill(128);
    for(let i=0;i<ch2.pixels.length;i+=4){
      if((i%320)>=160)ch2.pixels[i+1]=200; // right half saturated blue (Cb=200)
    }
    assert.equal(ch2.pass(70),0);
    assert.equal(ch2.pixels[2*(60*160+20)],128); // neutral left half unchanged
    assert.ok(ch2.pixels[2*(60*160+120)]<120);   // saturated right half darkened
  });
  await t.test('uncapped dual-radius halation distinguishes Portra, Gold 200, and CineStill 800T',()=>{
    const files=card(),bank=files['PHYS.BIN'];
    files['P08.Y33']=file('P08.Y33');
    files['SLOTS.TXT']=Buffer.from('03 04 09 01 02 06');
    for(const id of [2,3,8]){
      const y=files['P0'+id+'.Y33'];
      y[40]=0; y[41]=0; y.writeUInt16LE(0,18); // isolate optical halation & split-tone
      bank.writeUInt32LE(crc32(y),72+64*id);
    }
    bank.writeUInt32LE(crc32(bank.subarray(12)),8);
    const {pixels,pass,sd}=camera(files);
    assert.deepEqual(sd.slice(0,3).map(s=>s.roll),[3,4,9]);
    function edge(code,horizontal){
      pixels.fill(128);
      for(let y=0;y<120;y++)for(let x=0;x<160;x++){
        if(horizontal?y>=64:x>=80)pixels[2*(y*160+x)]=255;
      }
      assert.equal(pass(code),0);
      const at=d=>2*(horizontal?(64-d)*160+80:64*160+80-d);
      const val=d=>[0,1,3].map(i=>pixels[at(d)+i]-128);
      assert.deepEqual(val(0),[127,0,0]); // white core strictly protected
      const far=val(64);
      const rel=d=>val(d).map((v,k)=>v-far[k]); // halation delta relative to roll's distant split-tone
      const [Y,Cb,Cr]=rel(2);
      assert.ok(Y>rel(12)[0] && rel(12)[0]>rel(32)[0]);
      assert.ok(val(32)[0]>0);
      assert.ok(Cb<0 && Cr>0);
      return [Y,Cb,Cr,rel(32)];
    }
    const [portra,gold,cine]=codes.slice(0,3).map(code=>{
      const result=edge(code,false);
      assert.deepEqual(edge(code,true),result); // isotropic H/V response
      return result;
    });
    assert.ok(portra[0]>=6 && portra[0]<cine[0]);
    assert.ok(gold[1]<portra[1]);                 // Gold 200 warmer blue suppression
    assert.ok(cine[2]>25 && cine[2]>2*portra[2]); // CineStill 800T uncapped crimson halation (>25 Cr!)
    assert.deepEqual(portra[3].slice(1),[0,0]);   // Portra distant bloom stays neutral
    assert.ok(cine[3][2]>0);                      // CineStill 800T carries outer red halo tail
  });
  await t.test('zero diffusion, zero Eberhard, and zero grain independently disable their effects',()=>{
    const {pixels,capture,sd}=camera(configure(y=>{y[42]=0}));
    assert.equal(capture(70),0);
    assert.ok(pixels.some(v=>v!==128));
    assert.ok(sd[0].loaded);
    const off=camera(configure(y=>{y[40]=0;y[41]=0;y[42]=0;y.writeUInt16LE(0,18)}));
    assert.equal(off.pass(70),3);
    assert.equal(importedLuts.get(off.sd[0])[6],33);
  });
  await t.test('monochrome stays neutral, ART2/ART5 bypass stock effects and cancel before preview',()=>{
    const {pixels,pass,mem,run,trace}=camera();
    // ART5 (slot 4) applies neutral physical silver-halide luma grain with zero chroma cast
    assert.equal(pass(74),0);
    assert.ok(pixels.some((v,i)=>!(i%2)&&v!==128));
    assert.ok(pixels.every((v,i)=>!(i%2)||v===128));
    for(let i=0;i<pixels.length;i+=2)if(i%320>=160)pixels[i]=255;
    assert.equal(pass(83),0);
    assert.ok(pixels[158]>128);
    assert.ok(pixels.every((v,i)=>!(i%2)||v===128));
    // Cancellation exits both pre-effect hooks (0x6f56f75f ART2, 0x6f56fa62 ART5) before stock effects & preview
    mem.st32(cancel,1);
    for(const [start,code,end] of [[0x6f56f75f,69,0x6f56f89f],[0x6f56fa62,74,0x6f56fb1b]]){
      mem.st16(ctx+28216,code);
      assert.equal(run('full frame cancel',0,{a0:obj,a2:obj,d0:0,d2:0,start,end}).d0,2);
    }
    assert.equal(trace.standins.preview,undefined);
    // Unloaded / non-OM4H code falls cleanly back to stock Soft Focus (0x6f56f765) and Grainy Film (0x6f56fa68)
    mem.st32(cancel,0);
    for(const [start,stockEntry] of [[0x6f56f75f,0x6f56f765],[0x6f56fa62,0x6f56fa68]]){
      mem.st16(ctx+28216,0);
      assert.equal(run('full frame fallback',0,{a0:obj,a2:obj,d0:0,d2:0,start,end:stockEntry}).d0,0);
    }
  });
  await t.test('invalid geometry, disabled profiles and unassigned codes bypass any pixel writes',()=>{
    const {pixels,pass,mem,capture}=camera();
    for(const [w,h] of [[0,120],[160,0],[163,120],[160,119],[4036,3024],[4032,3026]])
      assert.equal(pass(70,w,h),3);
    for(const code of [0,68,75,76,77,84,65535])assert.equal(pass(code),3);
    mem.st32(cancel,1);
    assert.equal(capture(70),2);
    assert.ok(pixels.every(v=>v===128));
  });
  await t.test('native vignette, ordinary OM3P, missing and failed Y33 leave no active texture',()=>{
    const lut=Buffer.alloc(722);
    lut.write('LUT1');lut.writeUInt16LE(8,6);
    for(let i=0;i<64;i++)lut.writeUInt16LE(800,574+2*i);
    const files=card();
    files['P02.Y33'][2000]^=1;
    delete files['P03.Y33'];
    const {pixels,capture,pass}=camera(files,[lut]);
    assert.equal(pass(70),3);
    assert.equal(pass(71),3);
    assert.equal(pass(72),3);
    assert.equal(capture(70,{
      0x6f1a6b53:['vignette scratch',0,4,svc=>{assert.equal(svc,103);return 0x60192000}],
      0x6f1a6b4e:['release scratch',0,4,svc=>{assert.equal(svc,104);return 0}],
    }),0);
    assert.ok(pixels[0]<120 && pixels[1]===128);
    assert.equal(camera({'LOOKS.BIN':file('LOOKS.BIN')}).pass(70),3);
  });
});
