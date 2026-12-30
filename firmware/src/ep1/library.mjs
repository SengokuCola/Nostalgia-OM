// E068 Fn carousel. The GUI still passes only native Picture Mode IDs.
import {sha256} from '../../ep1_container.mjs';
import {count} from './film-box.mjs';
import {encode} from './osd.mjs';

const base=0x6f191420, entry=0x6f331500;
export const library={entry,counters:0x6f338400,tiles:0xaf5d0000,view:0xaf1b7f20,
  gui:0xaf1b7f10,cursor:0xaf1b7f14,preview:0xaf1b7fa0};
const hex=n=>'0x'+n.toString(16);

export function libraryOps(blocks,compile){
  const ops=[];
  const record=0x6f2d4e24-base;
  if(blocks[0].readUInt32LE(record)!==0x138885d4 ||
     !blocks[0].subarray(record+4+4934*4,record+4+4936*4).every(v=>v===0))
    throw Error('Unexpected E068 MODE settings layout');
  function reserve(a,size){
    const b=blocks[0].subarray(a-base,a-base+size);
    if(b.length!==size || !b.every(v=>v===255))throw Error('Occupied E068 library area '+hex(a));
    return b;
  }
  function add(a,bytes,note){
    ops.push({block:0,offset:hex(a-base),new:bytes.toString('hex'),
      expect_sha256:sha256(reserve(a,bytes.length)),note});
  }
  function hook(a,prior,offset,note){
    const b=Buffer.alloc(prior.length/2,0xcb);
    b[0]=0xdc;
    b.writeInt32LE(entry+offset-a,1);
    ops.push({block:0,offset:hex(a-base),expect:prior,new:b.toString('hex'),note});
  }
  reserve(library.tiles-0x40000000,20*4096);
  reserve(0x6f1b7f10,0xf0);
  const symbols={...library,menu:0x6f3c6dc7,menu_return:0x6f332c13,
    get_info:0x6f34ca1e,set_info:0x6f39524f,set_multi:0x6f394801,move_return:0x6f39527d,
    set_timer:0x6f351c97,event_noop:0x6f3915ed,
    filmbox_off:0xaf5e7fd0,filmbox_stock:0xaf5e7fd4,filmbox_ok_hold:0xaf5e7fd8,filmbox_fn_seen:0xaf5e7fdc,
    rows_base:0x6f33444c,
    convert:0x6f1b6780,render:0x6f1b6790,validate:0x6f1b3085,
    event_return:0x6f3911ca,loop_test:0x6f1b3421,flush:0x6f1f74f7};
  const code=compile(hex(entry-base),Object.entries(symbols).map(([k,v])=>k+' = '+hex(v)+';').join('\n    '));
  if(code.length<=0x800 || code.length>0x1100)throw Error('E068 library code size');
  add(entry,code,'Fn OM3MOD library and atomic single-slot import');
  const digits=Buffer.alloc(20*224,255);
  for(let i=0;i<20;i++){
    const {w,h,pixels}=count(i+1,20), bytes=encode(w,h,pixels);
    if(bytes.length>224)throw Error('E068 library counter overflow');
    bytes.copy(digits,i*224);
  }
  add(library.counters,digits,'Film Box counters 01/20 through 20/20');
  hook(0x6f332c0d,'fcffba410900',0,'Enter the Fn library only with a validated OM bank');
  hook(0x6f395278,'cd89f5f018',0x80,'Map Fn movements to native color slots');
  hook(0x6f1b3419,'232cfcdb08421b6f',0x100,'Return after validating a single Fn roll');
  hook(0x6f3911c2,'8300fc82e40f2460',0x800,'Read Fn direction before the native dial counters are consumed');
  return ops;
}
