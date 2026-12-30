// Downsample the same built-in covers as LookLab to its 48 x 48 card
// format, using exact smooth OM-3 colors in the 256-color OSD palette (80..255).
import {readFileSync} from 'node:fs';
import {rollTile} from './film-art.mjs';
import {PALETTE_BASE,paletteEntries,colorIndex,colorTable256} from './palette.mjs';

const stock=JSON.parse(readFileSync(new URL('../../../spectra/src/data/camera-labels.json',import.meta.url),'utf8'));
const lut=colorTable256();

export function colorTable(){
  return lut;
}

const yuvDist=(a,b)=>1.5*(a.y-b.y)**2+2*(a.u-b.u)**2+2*(a.v-b.v)**2;
function ycbcrToRgb(y,cb,cr){
  const clamp=v=>Math.max(0,Math.min(255,v));
  return [clamp(y+1.402*(cr-128)),clamp(y-.344136*(cb-128)-.714136*(cr-128)),clamp(y+1.772*(cb-128))];
}
function lutIndex(y,u,v){
  const q=n=>Math.max(0,Math.min(255,Math.round(n)))>>4;
  return lut[(q(y)<<8)|(q(u)<<4)|q(v)];
}

function builtIn({pixels,palette}){
  const src=Buffer.from(pixels,'base64'), pal=Buffer.from(palette,'base64');
  const bits=src.length/800;
  if(![2,4].includes(bits) || pal.length!==64)throw Error('Invalid OM cover');
  const palColors=Array.from({length:1<<bits},(_,i)=>{
    const y=pal[4*i],u=pal[4*i+1],v=pal[4*i+3];
    const [r,g,b]=ycbcrToRgb(y,u,v);
    return {r,g,b,y,u,v};
  });
  const idx80=new Uint8Array(6400);
  for(let i=0;i<6400;i++){
    const bit=i*bits;
    idx80[i]=(src[bit>>3]>>(8-bits-bit%8))&((1<<bits)-1);
  }
  const scale=80/48;
  if(bits===2){
    const counts=[0,0,0,0];
    for(let i=0;i<6400;i++)counts[idx80[i]]++;
    const bodyIdx=counts.indexOf(Math.max(...counts));
    const tile=new Array(2304);
    for(let y=0;y<48;y++){
      const y0=y*scale,y1=(y+1)*scale,iy0=Math.floor(y0),iy1=Math.min(79,Math.floor(y1-1e-6));
      for(let x=0;x<48;x++){
        const x0=x*scale,x1=(x+1)*scale,ix0=Math.floor(x0),ix1=Math.min(79,Math.floor(x1-1e-6));
        const wts=[0,0,0,0];
        for(let sy=iy0;sy<=iy1;sy++){
          const wy=Math.min(y1,sy+1)-Math.max(y0,sy);
          for(let sx=ix0;sx<=ix1;sx++)wts[idx80[sy*80+sx]]+=(Math.min(x1,sx+1)-Math.max(x0,sx))*wy;
        }
        let best=0,bw=-1;
        for(let k=0;k<4;k++){
          const boost=k!==bodyIdx&&y<40?1.15:1;
          if(wts[k]*boost>bw){bw=wts[k]*boost;best=k}
        }
        tile[y*48+x]=best;
      }
    }
    const map=palColors.map(c=>lutIndex(c.y,c.u,c.v));
    return {pixels:tile,map};
  }
  // 16-color painted OM-3 ends (Portra 800, Gold 200, ColorPlus 200): area average + crisp text,
  // then pick the best 4 smooth solid colors from our 176-entry OM-3 palette (zero dithering).
  const rgb48=new Float32Array(2304*3);
  for(let y=0;y<48;y++){
    const y0=y*scale,y1=(y+1)*scale,iy0=Math.floor(y0),iy1=Math.min(79,Math.floor(y1-1e-6));
    for(let x=0;x<48;x++){
      const x0=x*scale,x1=(x+1)*scale,ix0=Math.floor(x0),ix1=Math.min(79,Math.floor(x1-1e-6));
      let r=0,g=0,b=0,wsum=0,maxY=-1,minY=999,maxC=palColors[0],minC=palColors[0];
      for(let sy=iy0;sy<=iy1;sy++){
        const wy=Math.min(y1,sy+1)-Math.max(y0,sy);
        for(let sx=ix0;sx<=ix1;sx++){
          const w=(Math.min(x1,sx+1)-Math.max(x0,sx))*wy,c=palColors[idx80[sy*80+sx]];
          r+=c.r*w;g+=c.g*w;b+=c.b*w;wsum+=w;
          if(c.y>maxY){maxY=c.y;maxC=c}
          if(c.y<minY){minY=c.y;minC=c}
        }
      }
      r/=wsum;g/=wsum;b/=wsum;
      const avgY=.299*r+.587*g+.114*b;
      if(maxY-minY>85){
        const pick=maxY-avgY<avgY-minY||(maxY>210&&avgY>minY+25)?maxC:minC;
        r=r*.35+pick.r*.65;g=g*.35+pick.g*.65;b=b*.35+pick.b*.65;
      }
      const o=(y*48+x)*3;
      rgb48[o]=r;rgb48[o+1]=g;rgb48[o+2]=b;
    }
  }
  const freq=new Map();
  const pixYuv=Array.from({length:2304},(_,i)=>{
    const r=rgb48[i*3],g=rgb48[i*3+1],b=rgb48[i*3+2];
    const y=.299*r+.587*g+.114*b,u=128+(b-y)*.564,v=128+(r-y)*.713;
    const idx=lutIndex(y,u,v);
    freq.set(idx,(freq.get(idx)??0)+1);
    return {y,u,v,w:y>215?3:1};
  });
  const cand=[...freq.entries()].sort((a,b)=>b[1]-a[1]).slice(0,14).map(([idx])=>paletteEntries[idx-PALETTE_BASE]);
  while(cand.length<4)cand.push(paletteEntries[cand.length]);
  let best=cand.slice(0,4),error=Infinity;
  for(let a=0;a<cand.length;a++)for(let b=a+1;b<cand.length;b++)
    for(let c=b+1;c<cand.length;c++)for(let d=c+1;d<cand.length;d++){
      const p=[cand[a],cand[b],cand[c],cand[d]];
      let e=0;
      for(const s of pixYuv){
        let m=Infinity;
        for(const q of p){const dd=yuvDist(s,q);if(dd<m)m=dd}
        e+=s.w*m;
        if(e>=error)break;
      }
      if(e<error){error=e;best=p}
    }
  const tile=pixYuv.map(s=>{
    let bi=0,bd=Infinity;
    for(let k=0;k<4;k++){const dd=yuvDist(s,best[k]);if(dd<bd){bd=dd;bi=k}}
    return bi;
  });
  return {pixels:tile,map:best.map(v=>v.index)};
}

export function bakedLabels(){
  const rows=[];
  function add(name,{pixels,map}){
    const row=Buffer.alloc(608);
    if(name.length>15 || pixels.length!==2304 || pixels.some(v=>v>3))throw Error('Invalid OM tile');
    row.write(name,0,'ascii');
    map.forEach((id,i)=>{
      const {y,u,v}=paletteEntries[id-PALETTE_BASE];
      row.set([y,u,y,v].map(Math.round),16+4*i);
    });
    pixels.forEach((p,i)=>row[32+(i>>2)]|=p<<(6-(i%4)*2));
    rows.push(row);
  }
  for(const [name,label] of Object.entries(stock)){
    if(name)add(name,builtIn(label));
  }
  const idx=rgb=>colorIndex(rgb);
  for(const [name,top,bottom,rgbs,opts] of [
    ['Ultramax 400','ULTRA','400',[0x1d3c78,0xf5c11e,0xe87a1e,0xd62828],{headerInk:3}],
    ['Reala Ace','REALA','ACE',[0x7d858d,0xf4f6f7,0x2a7b4f,0x23272b],{headerInk:3}],
    ['Eterna','ETERNA','500',[0x1f2426,0xe6dec8,0x3a8559,0x201f20],{headerInk:3}],
    ['Instax Mini','INSTAX','MINI',[0x7a8ea3,0xfaf8f5,0xe05a7b,0x30353b],{headerInk:3}],
  ])add(name,{pixels:rollTile(top,bottom,opts),map:rgbs.map(idx)});
  const listed=Buffer.concat([...rows,Buffer.alloc(16)]);
  rows.length=0;
  add('',{pixels:rollTile('OM','FILM',{headerInk:3}),map:[0x5b6a62,0xc4bd9e,0xd1ae54,0x393c34].map(idx)});
  const generic=rows.pop();
  for(let i=1;i<=6;i++)add('',{
    pixels:rollTile('OM','0'+i,{headerInk:3}),
    map:[0x19191e,0xf3e9cd,[0xe34b31,0x164978,0x407542,0xdab958,0x754675,0xe99b20][i-1],0x17191b].map(idx),
  });
  return {listed,generic,unnamed:Buffer.concat(rows)};
}
