import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,readFileSync,rmSync,writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {buildEp1} from '../../../firmware/ep1.mjs';
import {importToneOps} from '../../../firmware/src/ep1/import-tone.mjs';
import {loadCore,readBuiltFirmware,sha256} from './firmware.mjs';
import {machine,B0} from './ui-core.mjs';

const ENTRY=0x6f1b8000, OUT=0xaf1b4400, SRC=0x60320000;
const {EP1_V26:stock,OM3_EMU,OM3_TOOLCHAIN}=process.env;
const read=path=>readFileSync(new URL('../../../'+path,import.meta.url));

test('E068 import refuses overlapping code, tables or occupied OE0 space',()=>{
  const code=Buffer.alloc(ENTRY-B0+8192,255);
  assert.throws(()=>importToneOps([code],()=>Buffer.alloc(2049)),/exceeds/);
  code[code.length-1]=0;
  assert.throws(()=>importToneOps([code],()=>Buffer.alloc(1)),/already in use/);
});

// Independent floating-point neutral axis of spectra/src/physical/hw_isp.ts.
// Include the fine shadow knots and the signed Cb/Cr luma corrections.
function referenceY33(file) {
  const index=x=>Math.max(0,Math.min(255,Math.round(x)));
  let prev=0;
  return Array.from({length:256},(_,i)=>{
    const p=(i/255)**2.2*255*1.10/4, q=p<1?256+p*64:p;
    const lo=Math.floor(q), hi=lo===319?1:lo+1, t=q-lo;
    const [r,g,b]=[64,704,1344].map(pos=>
      (file.readUInt16LE(pos+lo*2)*(1-t)+file.readUInt16LE(pos+hi*2)*t)*255/4095);
    const cb=index(128-.168736*r-.331264*g+.5*b);
    const cr=index(128+.5*r-.418688*g-.081312*b);
    const y=.299*r+.587*g+.114*b+file.readInt8(18368+4*cb)+file.readInt8(19392+4*cr);
    prev=Math.min(1023,Math.max(prev,Math.round(y*1023/255)));
    return prev;
  });
}

// Forward the same test patches through the Q8 matrix, three gamma ramps
// and signed Cb/Cr tables using floating-point arithmetic on the host.
function referenceWheel(file) {
  const cbcr=([r,g,b])=>[-.168736*r-.331264*g+.5*b,.5*r-.418688*g-.081312*b];
  const clip=x=>Math.min(255,Math.max(0,x));
  function develop(rgb) {
    const gamma=[0,1,2].map(ch=>{
      const k=clip(rgb.reduce((sum,v,j)=>sum+
        file.readInt16LE(ch*6+j*2)/256*(v/255)**2.2*255*1.10/4,0));
      const q=k<1?256+64*k:k, i=Math.floor(q), t=q-i, p=64+640*ch;
      const next=i===319?1:i===255?255:i+1;
      return (file.readUInt16LE(p+2*i)*(1-t)+file.readUInt16LE(p+2*next)*t)*255/4095;
    });
    const [cb,cr]=cbcr(gamma).map(v=>clip(Math.round(128+v)));
    return [cb,cr].map((v,i)=>clip(v+file.readInt8(18369+cb*4+i)+file.readInt8(19393+cr*4+i)));
  }
  return [[1,0,0],[1,1,0],[0,0,1],[0,1,0],[0,1,1],[1,0,1]].map(axis=>{
    let dot=0,cross=0,energy=0;
    for(const grey of [64,96,128,160,192]){
      const neutral=develop([grey,grey,grey]);
      for(const level of [16,32,48]){
        const rgb=axis.map(v=>grey+(v?level:-level));
        const [x,y]=cbcr(rgb);
        const [u,v]=develop(rgb).map((c,i)=>c-neutral[i]);
        dot+=x*u+y*v;
        cross+=y*u-x*v;
        energy+=x*x+y*y;
      }
    }
    const sat=Math.min(40,Math.max(-40,Math.round(128*(dot/energy-1))));
    const hue=Math.min(16,Math.max(-16,Math.trunc(8192*cross/energy/(128+sat))));
    return {sat,hue};
  });
}

test('MN10300 converts OM3P and OM4H in the decoded E068 firmware',{
  skip:!stock||!OM3_EMU||!OM3_TOOLCHAIN,
},async t=>{
  const dir=mkdtempSync(join(tmpdir(),'ep1-import-tone-'));
  t.after(()=>rmSync(dir,{recursive:true,force:true}));
  const patches=join(dir,'patches.json');
  const config=JSON.stringify({base:'2.6',filmBox:true,omCard:true,ops:[]});
  writeFileSync(patches,config);
  const build=await buildEp1({stock,patches,out:join(dir,'image'),version:'test',sourceHash:sha256(config)});
  const fw=await readBuiltFirmware(build.image,build.proof);
  const {mem,run}=machine({...fw,core:await loadCore()});
  const bytes=(addr,n)=>Buffer.from(Array.from({length:n},(_,i)=>mem.ld8(addr+i)));
  function convert(source,physical=false,valid=true) {
    const input=Buffer.alloc(1024,0x5a);
    input.fill(0,0,722);
    input.write('LUT1');
    input.writeUInt16LE(32,6);
    input.write('Test roll',706);
    mem.dbgWrite(OUT,input);
    if(source)mem.dbgWrite(SRC,source);
    const {d0}=run('import tone',ENTRY,{a0:!physical&&source?SRC:0,
      a1:physical?SRC:0,mask:0xf0,frame:20});
    const output=bytes(OUT,input.length);
    if(source)assert.deepEqual(bytes(SRC,source.length),source);
    if(!valid){
      assert.notEqual(d0,0);
      assert.deepEqual(output,input);
      return;
    }
    assert.equal(d0,0);
    input.writeUInt16LE(33,6);
    assert.deepEqual(output.subarray(0,16),input.subarray(0,16));
    const tail=physical?552:540;
    assert.deepEqual(output.subarray(tail),input.subarray(tail));
    const hue=Array.from({length:6},(_,i)=>output.readInt16LE(540+2*i));
    assert.ok(hue.every(v=>Math.abs(v)<=16));
    const curve=Array.from({length:256},(_,i)=>output.readUInt16LE(16+2*i));
    assert.ok(curve.every((v,i)=>v<=1023 && (!i || v>=curve[i-1])));
    const wheel=Array.from({length:6},(_,i)=>output.readInt16LE(528+2*i));
    assert.ok(wheel.every(v=>Math.abs(v)<=(physical?40:80)));
    return {curve,wheel,hue};
  }

  const blank=Buffer.alloc(64);
  assert.deepEqual(convert(blank).curve,Array.from({length:256},(_,i)=>Math.round(i*1023/255)));
  const vectors=JSON.parse(read('spectra/src/data/tone_hsm.json')).test_vectors;
  for(const {h,s,m,lut} of vectors){
    const row=Buffer.from(blank);
    row.set([s,m,h],44);
    const {curve}=convert(row);
    assert.ok(curve.every((v,i)=>Math.abs(v-lut[i])<=2),'H/S/M '+[h,s,m]);
  }
  const row=Buffer.from(blank);
  row[39]=7; row[40]=-7; row[41]=2;
  row[24+3]=5; // Red is OM sector 3 and the first E-P1 axis.
  const {curve,wheel}=convert(row);
  assert.deepEqual([curve[0],curve[255]],[56,953]);
  assert.ok(wheel[0]>0 && wheel.slice(1).every(v=>v===0));
  convert(null,false,false);
  for(const [pos,v] of [[35,-6],[39,8],[40,-8],[41,3],[44,-8],[45,8],[46,-8]]){
    const bad=Buffer.from(blank);
    bad[pos]=v;
    convert(bad,false,false);
  }

  const unique=new Set(), wheels=new Set();
  const phys=read('card/standard/PHYS.BIN');
  for(let j=0;j<20;j++){
    if(!phys[36+64*j])continue;
    const file=read('card/standard/P'+String(j).padStart(2,'0')+'.Y33');
    const expected=referenceY33(file), {curve:actual,wheel,hue}=convert(file,true);
    const errors=actual.map((v,i)=>Math.abs(v-expected[i]));
    // Rounding across a chroma bin boundary can change dY by one 8-bit step.
    assert.ok(Math.max(...errors)<=5 && errors.reduce((a,b)=>a+b,0)/256<.25);
    const target=referenceWheel(file);
    assert.ok(wheel.every((v,i)=>Math.abs(v-target[i].sat)<=3),'saturation in slot '+j);
    assert.ok(hue.every((v,i)=>Math.abs(v-target[i].hue)<=2),'hue in slot '+j);
    if(j<6){
      assert.ok(hue.some(v=>v!==0));
      unique.add(actual.join(','));
      wheels.add(wheel.join(','));
    }
  }
  assert.equal(unique.size,6);
  assert.equal(wheels.size,6);
  const bad=read('card/standard/P00.Y33');
  bad.writeUInt16LE(4096,1982);
  convert(bad,true,false);
  bad.writeUInt16LE(0,1982);
  bad[20]=0;
  convert(bad,true,false);
});
