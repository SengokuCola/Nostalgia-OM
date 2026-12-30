// Build the small fixed-point tables used by the E068 SD import routine.
// No camera image, card file or browser runtime is needed to generate them.
import {sha256} from '../../ep1_container.mjs';

const entry=0x6f1b8000, offset=entry-0x6f191420, data=entry+0x800;
const hex=x=>'0x'+x.toString(16);
const clamp=(x,lo,hi)=>Math.max(lo,Math.min(hi,x));

// Natural cubic spline basis. With fixed input nodes the ordinate is linear
// in the knot displacements. Interpolate these weights in the camera instead
// of solving two splines for every look, as spectra/src/tone.ts does.
function basis(x,k) {
  const n=x.length, y=x.map((_,i)=>Number(i===k));
  const m=new Array(n).fill(0), u=new Array(n).fill(0);
  for(let i=1;i<n-1;i++) {
    const h=x[i]-x[i-1], g=x[i+1]-x[i], ratio=h/(h+g);
    const p=ratio*m[i-1]+2;
    m[i]=(ratio-1)/p;
    u[i]=(6*((y[i+1]-y[i])/g-(y[i]-y[i-1])/h)/(h+g)-ratio*u[i-1])/p;
  }
  for(let i=n-2;i>=0;i--)m[i]=m[i]*m[i+1]+u[i];
  return v=>{
    let i=0;
    while(i<n-2 && v>x[i+1])i++;
    const h=x[i+1]-x[i], b=(v-x[i])/h, a=1-b;
    return a*y[i]+b*y[i+1]+((a*a*a-a)*m[i]+(b*b*b-b)*m[i+1])*h*h/6;
  };
}

function tables() {
  const words=[], symbols=[];
  const mark=name=>symbols.push(name+' = '+hex(data+2*words.length)+';');

  // E-P1 LUT1 operates on post-ISP display-referred luminance (where 18% grey
  // already sits near 128 rather than 117). Using 1.10/4 instead of OM-3's raw
  // 1.427/4 (-0.38 EV) aligns neutral midtones and prevents highlight blowout.
  // The final 64 samples subdivide the first interval.
  mark('y33_positions');
  for(let i=0;i<256;i++) {
    const p=255*(i/255)**2.2*(1.10/4);
    const q=p<1?256+p*64:p, k=Math.floor(q);
    words.push(64+2*k,64+2*(k===319?1:k+1),Math.round((q-k)*4096));
  }

  // OM3_CAL.contrast and CON_X in spectra/src/preview.ts. E-P1 Y is
  // already display-referred. Apply the contrast adjustment before H/S/M.
  mark('contrast_curves');
  const x=[0,.15,.3,.45,.6,.75,.85,.92,1];
  const c=[0,-.0042,-.0216,-.0039,.0053,.0265,.0442,.0684,0];
  for(let level=-2;level<=2;level++)for(let i=0;i<256;i++) {
    const y=i/255;
    let j=0;
    while(y>x[j+1])j++;
    const d=c[j]+(c[j+1]-c[j])*(y-x[j])/(x[j+1]-x[j]);
    words.push(Math.round(clamp(y+level*d,0,1)*1023));
  }
  mark('steps');
  for(let i=-7;i<=7;i++)words.push(Math.trunc(i*4096/7));
  // The neutral-midtones curve has four fixed nodes around mid-grey.
  for(const mid of [false,true]) {
    mark(mid?'bend_mid':'bend_zero');
    const knots=mid?[0,130,473,832,1023]:[0,130,473,474,476,477,832,1023];
    const weights=[basis(knots,1),mid?basis(knots,2):()=>0,basis(knots,knots.length-2)];
    for(let i=0;i<=128;i++)for(const weight of weights)
      words.push(Math.round(weight(Math.min(i*8,1023))*4096));
  }

  // Reduce LookLab's overlapping 12 saturation sectors at the six E-P1
  // axes R,Y,B,G,C,M (spectra/src/preview.ts, sectorLut + OM3_CAL).
  // -128 on TruePic IV removes chroma. Do not assume OM-3 hue units.
  mark('sat_gains');
  const centre=[12197,9466,8192,6736,3095,30401,28945,27489,24212,20753,16111,15019];
  const width=[3823,5461,3959,2685,5006,9057,6872,2867,4642,6690,8055,5643];
  const up=[306,171,618,256,517,32,622,428,724,254,250,812];
  const down=[988,327,1032,493,560,186,568,474,980,389,233,498];
  for(const sector of [3,0,6,10,8,4]) {
    const w=centre.map((v,j)=>{
      const dx=(centre[sector]-v+49152)%32768-16384;
      return Math.cos(clamp(dx/width[j],-1,1)*Math.PI/2);
    });
    const gain=128*256*1.5/(5000*w.reduce((a,b)=>a+b,0));
    w.forEach((v,j)=>words.push(Math.round(v*up[j]*gain),Math.round(v*down[j]*gain)));
  }
  // Project each axis onto its input Cb/Cr vector and its perpendicular.
  // The grey before each triplet removes casts at that particular exposure.
  // Resident from the first OE0 read, between film_setup and y_files.
  const probeBase=0x6f1b7200, samples=[];
  const linear=v=>Math.round(256*255*(v/255)**2.2*(1.10/4));
  for(const mask of [4,6,1,2,3,5]){
    const axis=[4,2,1].map(bit=>mask&bit?1:-1);
    const [r,g,b]=axis;
    const cb=-.168736*r-.331264*g+.5*b, cr=.5*r-.418688*g-.081312*b;
    const gain=8192*128/((cb*cb+cr*cr)*5*(16**2+32**2+48**2));
    for(const m of [64,96,128,160,192])for(const d of [0,16,32,48])
      samples.push(...axis.map(v=>linear(m+v*d)),Math.round(cb*d*gain),Math.round(cr*d*gain));
  }
  const probes=Buffer.alloc(samples.length*2);
  samples.forEach((v,i)=>probes.writeInt16LE(v,i*2));
  symbols.push('probes = '+hex(probeBase)+';','probes_end = '+hex(probeBase+probes.length)+';');
  const bytes=Buffer.alloc(words.length*2);
  words.forEach((v,i)=>bytes.writeInt16LE(v,i*2));
  return {bytes,probes,probeBase,symbols:symbols.join('\n    ')};
}

export function importToneOps(blocks,compile) {
  const reserved=blocks[0].subarray(offset,offset+0x2000);
  if(reserved.length!==0x2000 || !reserved.every(b=>b===255))
    throw Error('E068 tone import region already in use');
  const {bytes,probes,probeBase,symbols}=tables();
  const code=compile(hex(offset),symbols);
  if(!code.length || code.length>data-entry || bytes.length>0x1800)
    throw Error('E068 tone import exceeds its OE0 reservation');
  const image=Buffer.alloc(data-entry+bytes.length,255);
  code.copy(image);
  bytes.copy(image,data-entry);
  const at=probeBase-0x6f191420, old=blocks[0].subarray(at,at+probes.length);
  if(old.length!==probes.length || !old.every(v=>v===255))throw Error('E068 probe area occupied');
  return [{block:0,offset:hex(at),expect_sha256:sha256(old),new:probes.toString('hex'),
    note:'OM4H five exposure levels and 90 colour probes'},
    {block:0,offset:hex(offset),expect_sha256:sha256(reserved.subarray(0,image.length)),
    new:image.toString('hex'),note:'OM3P tone and saturation, OM4H neutral ramp and six-axis colour fit'}];
}
