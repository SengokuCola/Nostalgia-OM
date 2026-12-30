// Read the private OE0 graphics directory, never synthesize a draw. Only
// declared glyphs and 8-bit type-7 bitmaps inside this build's regions are eligible.
import {library} from '../../../firmware/src/ep1/library.mjs';
import {FILM8} from '../../../firmware/src/ep1/film-box.mjs';
const gpu=0xaf334400, offset=gpu-0xaf191420;

export function filmAtlas(oe0,mem){
  if(oe0.toString('ascii',offset,offset+8)!=='EP1BOX01')return null;
  const length=oe0.readUInt32LE(offset+8), start=oe0.readUInt32LE(offset+12);
  if(start!==1324 || length<=start || length>0x4000)throw Error('Invalid Film Box bounds');
  const desc=[];
  for(let i=0;i<3;i++)desc.push(16+20*i);
  for(let row=0;row<12;row++)for(let j=0;j<5;j++)desc.push(80+104*row+20*j);
  const entries=new Map(),rom4=[],imports=[];
  for(const [i,pos] of desc.entries()){
    const a=offset+pos,pointer=oe0.readUInt32LE(a+4);
    const w=oe0.readUInt16LE(a+8),h=oe0.readUInt16LE(a+10);
    const x=oe0.readUInt16LE(a),y=oe0.readUInt16LE(a+2);
    const colors=Array.from({length:4},(_,j)=>oe0.readUInt16LE(a+12+2*j));
    const role=i<3?'title':['rail','previous','current','next','count'][(i-3)%5];
    const mode=i>=3 && ['current','count'].includes(role)?1+Math.floor((i-3)/5):undefined;
    if(!w || !h || x+w>270 || y+h>204)throw Error('Invalid Film Box descriptor');
    if(colors[0]===FILM8.marker){
      const expectedPtr=role==='rail'?FILM8.railRam:
        FILM8.builtinRam+(((Math.floor((i-3)/5)+({previous:11,current:0,next:1}[role])+12)%12)*4096)+(role==='current'?0:2560);
      if(pointer!==expectedPtr || colors.slice(1).some(c=>c!==255))
        throw Error('Invalid Film Box 8-bit descriptor');
      const item={x,y,w,h,colors,role,mode,indexed:true,end:pointer+4+w*h};
      const list=entries.get(pointer)??[];
      list.push(item);
      entries.set(pointer,list);
    } else {
      if(pointer<gpu+start || pointer+4>=gpu+length || pointer%4 ||
         oe0.readUInt32LE(offset+pointer-gpu)!==((1<<24)|((w-1)<<12)|(h-1)) ||
         colors.some(c=>c!==255 && c>15)) throw Error('Invalid Film Box descriptor');
      const item={x,y,w,h,colors,role,mode,indexed:false};
      const list=entries.get(pointer)??[];
      list.push(item);
      entries.set(pointer,list);
      rom4.push(pointer);
    }
    if(mem && (mem.ld32(gpu+pos+4)>>>0)!==pointer){
      const delta={previous:-1,current:0,next:1}[role];
      const slot=(Math.floor((i-3)/5)+delta+12)%12-6;
      const address=0xaf63f000+slot*4096+(delta===0?0:2560);
      const map=colors.map((_,j)=>mem.ld16(gpu+pos+12+2*j));
      if(!Number.isInteger(slot) || slot<0 || slot>=6 || (mem.ld32(gpu+pos+4)>>>0)!==address ||
         mem.ld32(address)!==((7<<24)|((w-1)<<12)|(h-1)) || map[0]!==FILM8.marker)
        throw Error('Unexpected imported Film Box descriptor');
      imports.push({address,item:{x,y,w,h,colors:map,role,mode,indexed:true,end:address+4+w*h}});
    }
  }
  const keys=[...new Set(rom4)].sort((a,b)=>a-b);
  keys.forEach((pointer,i)=>{
    for(const item of entries.get(pointer))item.end=keys[i+1]??gpu+length;
  });
  const hintsOff=FILM8.hintsBase-0x6f191420, hintsGpu=FILM8.hintsBase+0x40000000;
  if(oe0.length>=hintsOff+128 && oe0.toString('ascii',hintsOff,hintsOff+4)==='HNT1'){
    const hLen=oe0.readUInt32LE(hintsOff+4);
    if(hLen<=128 || hLen>0xb00)throw Error('Invalid Film Box hint bounds');
    const hKeys=[];
    for(let i=0;i<6;i++){
      const a=hintsOff+8+20*i, pointer=oe0.readUInt32LE(a+4);
      const x=oe0.readUInt16LE(a),y=oe0.readUInt16LE(a+2);
      const w=oe0.readUInt16LE(a+8),h=oe0.readUInt16LE(a+10);
      const colors=Array.from({length:4},(_,j)=>oe0.readUInt16LE(a+12+2*j));
      if(!w || !h || x+w>270 || y+h>204 || pointer<hintsGpu+128 || pointer+4>=hintsGpu+hLen || pointer%4 ||
         oe0.readUInt32LE(hintsOff+pointer-hintsGpu)!==((1<<24)|((w-1)<<12)|(h-1)) ||
         colors.some(c=>c!==255 && c>15))throw Error('Invalid Film Box hint descriptor');
      const item={x,y,w,h,colors,role:'hint',mode:undefined,indexed:false};
      const list=entries.get(pointer)??[];
      list.push(item);
      entries.set(pointer,list);
      hKeys.push(pointer);
    }
    const sorted=[...new Set(hKeys)].sort((a,b)=>a-b);
    sorted.forEach((pointer,i)=>{
      for(const item of entries.get(pointer))item.end=sorted[i+1]??hintsGpu+hLen;
    });
  }
  for(const {address,item} of imports){
    if(!entries.has(address))entries.set(address,[]);
    entries.get(address).push(item);
  }
  const guiIds=[692,693,463,694,512,513,117,114,116,118,119,115];
  if(mem && guiIds.includes(mem.ld32(library.gui)>>>0)){
    const n=mem.ld32(library.cursor)>>>0, mode=mem.ld32(0xaf1b7f1c)>>>0;
    if(n>=20 || mode<1 || mode>12)throw Error('Invalid Fn library index');
    for(const [j,role] of ['previous','current','next','count'].entries()){
      const pos=library.view+24+20*j;
      const p=mem.ld32(pos+4)>>>0;
      const target=j===3?library.counters+0x40000000+n*224:
        library.tiles+((n+j+19)%20)*4096+(j===1?0:2560);
      const [x,y,w,h]=[[27,42,32,32],[19,93,48,48],[27,158,32,32],[208,6,58,24]][j];
      const colors=Array.from({length:4},(_,k)=>mem.ld16(pos+12+2*k));
      const hdr=((j===3?1:7)<<24)|((w-1)<<12)|(h-1);
      if(p!==target || mem.ld32(p)!==hdr ||
        (j===3?colors.some(c=>c!==255 && (c<1 || c>15)):colors[0]!==FILM8.marker))
        throw Error('Invalid Fn library bitmap');
      entries.set(p,[{x,y,w,h,colors,role,mode,indexed:j!==3,end:p+(j===3?224:4+w*h)}]);
    }
  }
  return entries;
}

export function filmJob(atlas,mem,a){
  const pointer=mem.ld32(a+20)>>>0;
  const matches=atlas?.get(pointer);
  if(!matches)return;
  const x=mem.ld16(a+14),y=mem.ld16(a+16),w=mem.ld16(a+34),h=mem.ld16(a+36);
  const dstFmt=mem.ld16(a+12),srcFmt=mem.ld16(a+28),target=mem.ld32(a+4)>>>0;
  if(dstFmt===3){
    const item=matches.find(v=>v.indexed && v.x===x && v.y===y && v.w===w && v.h===h);
    if(!item || mem.ld16(a)!==1 || mem.ld32(a+8)!==960 || srcFmt!==3 ||
      mem.ld16(a+30) || mem.ld16(a+32) || mem.ld32(a+40)!==4 ||
      ![0xaeeee400,0xaef97000].includes(target))
      throw Error('Unexpected 8-bit Film Box graphics job');
    return {...item,pointer};
  }
  const item=matches.find(v=>!v.indexed && v.x===x && v.y===y && v.w===w && v.h===h &&
    v.colors.every((c,i)=>mem.ld16(a+44+i*2)===c));
  if(!item || mem.ld16(a)!==1 || mem.ld32(a+8)!==960 || dstFmt!==2 ||
    mem.ld32(a+24)!==item.w || srcFmt!==1 || mem.ld16(a+30) || mem.ld16(a+32) ||
    mem.ld32(a+40)!==4 || ![0xaf03fc00,0xaf094200].includes(target))
    throw Error('Unexpected Film Box graphics job');
  return {...item,pointer};
}

export function boundedBitmap(job,read){
  return addr=>{
    if(addr<job.pointer || addr>=job.end)throw Error('Film Box bitmap overflow');
    return read(addr);
  };
}
