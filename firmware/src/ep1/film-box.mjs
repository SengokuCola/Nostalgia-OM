// E068 BODY 2.6 one-row Fn picker. This entire OE0 interval is read at
// startup. Its end is the first byte of the upstream FL-08 EXIF routine.
import {readFileSync} from 'node:fs';
import {sha256} from '../../ep1_container.mjs';
import {cover,palette as artPalette,standard} from './film-art.mjs';
import {encode} from './osd.mjs';
import {UI,colorIndex,paletteWords} from './palette.mjs';

const base=0x6f191420, hintsBase=0x6f332d00, hintsEnd=0x6f333800, reserve=0x6f334200, assets=0x6f334400, entry=0x6f339600, end=0x6f33a000;
const gpu=assets+0x40000000, hintsGpu=hintsBase+0x40000000, hook=0x6f373d11, clutHook=0x6f518c58, clutEntry=entry+0x480;
export const FILM8={
  lut:assets+1344, clutRom:assets+1600,
  hintsBase, hintsDesc:hintsBase+8,
  railRam:0xaf5e4000, offFlag:0xaf5e7fd0, stockMode:0xaf5e7fd4, okHold:0xaf5e7fd8, fnSeen:0xaf5e7fdc,
  initFlag:0xaf5e7ff0, openFlag:0xaf5e7ff4, dirty8:0xaf5e7ff8, savedCtrl:0xaf5e7ffc,
  builtinRam:0xaf5e8000,
  marker:0x8007,
  fnValue:175, fnList:reserve, pageElem:reserve+0x20, valElem:reserve+0x20, emptyElem:reserve+0x38,
};

function requireBox(value,why) {
  if (!value) throw Error('E068 Film Box: '+why);
}

// OM-3 exact film gate chassis, dark recessed film channel, crisp off-white
// active card with top/bottom bevel, 1px hairline around the 48x48 tag,
// punched dark sprocket holes, and exact Leica red left pointer triangle.
function rail() {
  const w=78,h=172, pixels=new Uint8Array(w*h).fill(UI.CHASSIS);
  const fill=(x,y,width,height,v)=>{
    for(let j=y;j<y+height;j++)pixels.fill(v,j*w+x,j*w+x+width);
  };
  const set=(x,y,v)=>{pixels[y*w+x]=v};
  // Outer rounded bezel (x=6..77, y=0..171)
  fill(6,0,72,h,UI.BEZEL);
  for(const [x,y] of [[6,0],[7,0],[6,1],[76,0],[77,0],[77,1],[6,171],[7,171],[6,170],[76,171],[77,171],[77,170]])
    set(x,y,UI.CHASSIS);
  // 1px dark recess shadow inside outer bezel
  fill(7,1,70,h-2,UI.SHADOW);
  // Inner recessed film channel (#19191e)
  fill(8,2,68,h-4,UI.TRACK);
  for(const [x,y] of [[8,2],[75,2],[8,169],[75,169]])set(x,y,UI.SHADOW);
  // Active OM-3 off-white card (#ececef) with top white highlight & bottom muted bevel
  fill(9,55,66,64,UI.CARD);
  fill(9,55,66,1,UI.WHITE);
  fill(9,118,66,1,UI.MUTED);
  fill(9,54,66,1,UI.SHADOW);
  fill(9,119,66,1,UI.SHADOW);
  // Subtle 1px dark hairline framing the 48x48 tag so white-topped labels stay crisp
  fill(17,62,50,1,UI.BEZEL);
  fill(17,111,50,1,UI.BEZEL);
  fill(17,62,1,50,UI.BEZEL);
  fill(66,62,1,50,UI.BEZEL);
  // Punched dark sprocket holes along both edges (including inside the active card)
  for(let y=9;y<=161;y+=8)for(const x of [11,70])fill(x,y,3,4,UI.SHADOW);
  // OM-3 Leica red pointer triangle on the left gutter aimed at active card center
  [1,2,3,4,4,3,2,1].forEach((len,i)=>fill(1,83+i,len,1,UI.RED));
  return {w,h,pixels};
}

function encodeRailRle({w,h,pixels}) {
  const out=[h-1,(w-1)<<4|((h-1)>>8&15),(w-1)>>4,7];
  for(let i=0;i<pixels.length;){
    const c=pixels[i++];
    let run=1;
    while(run<255 && i<pixels.length && pixels[i]===c){run++;i++}
    out.push(run,c);
  }
  out.push(0);
  return Buffer.from(out);
}

// Neighboring modes stay in their actual navigation order, including
// mode 6 next to ART1 and mode 1 after ART6. Never force a mode on entry.
function face(i,w,label) {
  const pixels=i<6 ? standard(i,w,label) : cover(i-6,w);
  // Map film-art.mjs palette indices to exact 256-color OM-3 palette slots (80..255).
  const rgbs=[...artPalette];
  // Built-in covers with > 4 palette entries (ART2 PRO-MIST and ART4 EVERYTHING)
  // map cleanly to 4 rich OM-3 palette colors for compact 2-bit ROM storage.
  if(i===7){rgbs[9]=rgbs[8];rgbs[11]=rgbs[10]}
  if(i===9){rgbs[13]=rgbs[6];rgbs[3]=rgbs[6];rgbs[14]=rgbs[7]}
  const map=[];
  const out=new Uint8Array(pixels.length);
  for(let j=0;j<pixels.length;j++){
    const idx=pixels[j];
    requireBox(idx>0 && idx<rgbs.length,'unknown or transparent face color');
    let rgb=rgbs[idx];
    if(w===32 && i<6 && rgb===0xffffff)rgb=0x9a9fa8;
    const c=colorIndex(rgb);
    let slot=map.indexOf(c);
    if(slot<0){slot=map.length;map.push(c)}
    out[j]=slot;
  }
  requireBox(map.length<=4,'too many colors');
  while(map.length<4)map.push(map[0]);
  const packed=Buffer.alloc(4+out.length/4);
  for(let j=0;j<4;j++)packed[j]=map[j];
  for(let j=0;j<out.length;j++)packed[4+(j>>2)]|=out[j]<<(6-2*(j&3));
  return packed;
}

function title(rows){
  const w=rows[0].length+18,h=24;
  requireBox(h===rows.length+6 && w<=112 && rows.every(row=>/^[01]+$/.test(row)&&row.length===w-18),
    'invalid title artwork');
  const pixels=new Uint8Array(w*h);
  // OM-3 style circular red accent dot on the left of the title pill.
  for(let y=0;y<h;y++)for(let x=0;x<13;x++){
    if((x-6.5)**2+(y-11.5)**2<=14)pixels[y*w+x]=2;
  }
  rows.forEach((row,y)=>{
    for(let x=0;x<row.length;x++)if(row[x]==='1')pixels[(y+3)*w+14+x]=1;
  });
  return {w,h,pixels,map:[14,2,3]};
}

const digits=['75557','26227','71747','71717','55711','74717','74757','71111','75757','75717','11244'];
export function count(n,total=12){
  const w=58,h=24,pixels=new Uint8Array(w*h);
  const line=[Math.floor(n/10),n%10,10,Math.floor(total/10),total%10];
  for(const [j,d] of line.entries())for(let y=0;y<5;y++)for(let x=0;x<3;x++){
    if(!(Number(digits[d][y])&(4>>x)))continue;
    const at=(5+y*3)*w+6+j*10+x*2;
    for(let r=0;r<3;r++)pixels.fill(j<2?2:1,at+w*r,at+w*r+2);
  }
  return {w,h,pixels,map:[14,8,2]};
}

export function filmBoxArt(label='NATURAL') {
  // Keep Film Box assets strictly below library.counters (0x6f338400 = assets + 0x4000).
  const data=Buffer.alloc(0x4000);
  data.write('EP1BOX01');
  const titles=JSON.parse(readFileSync(new URL('box-title.json',import.meta.url),'utf8'));
  // Fixed tables right after the 1324-byte descriptor directory:
  // +1344 (32-byte aligned): 256-byte identity LUT for op=3
  // +1600: 704-byte 176-entry OM-3 YCbCr+Alpha CLUT for 0x9be00540..0x9be007fc
  // +2304: RLE-encoded 8-bit rail, then 12 packed built-in faces, then 4-bit titles & counts.
  for(let i=0;i<256;i++)data[1344+i]=i;
  paletteWords().copy(data,1600);
  const railBytes=encodeRailRle(rail());
  let next=2304;
  railBytes.copy(data,next);
  next=(next+railBytes.length+3)&~3;
  const builtinOffset=next;
  for(let i=0;i<12;i++){
    const big=face(i,48,label);
    big.copy(data,next); next+=big.length;
  }
  let at=16;
  const locations=new Map();
  function item4(bitmap,x,y){
    const {w,h,pixels,map}=bitmap;
    requireBox(x>=0 && y>=0 && x+w<=270 && y+h<=204,'outside menu area');
    if(!locations.has(bitmap)){
      const bytes=encode(w,h,pixels);
      requireBox(next+bytes.length<=data.length,'atlas exceeds OE0 reservation');
      locations.set(bitmap,next);
      bytes.copy(data,next);
      next=(next+bytes.length+3)&~3;
    }
    data.writeUInt16LE(x,at);
    data.writeUInt16LE(y,at+2);
    data.writeUInt32LE(gpu+locations.get(bitmap),at+4);
    data.writeUInt16LE(w,at+8);
    data.writeUInt16LE(h,at+10);
    for(let j=0;j<4;j++)data.writeUInt16LE(map[j]??255,at+12+j*2);
    at+=20;
  }
  function item8(ptr,w,h,x,y){
    requireBox(x>=0 && y>=0 && x+w<=270 && y+h<=204,'outside menu area');
    data.writeUInt16LE(x,at);
    data.writeUInt16LE(y,at+2);
    data.writeUInt32LE(ptr,at+4);
    data.writeUInt16LE(w,at+8);
    data.writeUInt16LE(h,at+10);
    data.writeUInt16LE(FILM8.marker,at+12);
    for(let j=1;j<4;j++)data.writeUInt16LE(255,at+12+j*2);
    at+=20;
  }
  for(const lang of ['zh-CN','zh-TW','en'])item4(title(titles[lang]),83,6);
  // The stock 2.6 lookup table stores Monotone before Portrait. The
  // on-screen 1..12 picker uses Portrait at 4 and Monotone at 5.
  const gui=[692,693,463,694,512,513,117,114,116,118,119,115];
  gui.forEach((id,i)=>{
    data.writeUInt16LE(id,at);
    at+=4;
    item8(FILM8.railRam,78,172,1,30);
    item8(FILM8.builtinRam+((i+11)%12)*4096+2560,32,32,27,42);
    item8(FILM8.builtinRam+i*4096,48,48,19,93);
    item8(FILM8.builtinRam+((i+1)%12)*4096+2560,32,32,27,158);
    item4(count(i+1),208,6);
  });
  requireBox(at===1324 && next<=data.length,'bad atlas layout');
  data.writeUInt32LE(next,8);
  data.writeUInt32LE(at,12);
  // Store builtinOffset in the 4-byte unused padding at 1324..1327 (1324 is 4-aligned).
  data.writeUInt32LE(assets+builtinOffset,1324);
  return data.subarray(0,next);
}

export function filmBoxHints() {
  const hints=JSON.parse(readFileSync(new URL('box-hint.json',import.meta.url),'utf8'));
  const data=Buffer.alloc(hintsEnd-hintsBase);
  data.write('HNT1',0);
  let descAt=8, next=128;
  for(const mode of ['on','off'])for(const lang of ['zh-CN','zh-TW','en']){
    const rows=hints[lang+'_'+mode];
    const h=rows.length,w=rows[0].length;
    requireBox(w===132 && h===14 && rows.every(r=>/^[0-3]+$/.test(r)&&r.length===w),'invalid hint artwork');
    const pixels=Uint8Array.from(rows.flatMap(r=>[...r].map(Number)));
    const bytes=encode(w,h,pixels);
    requireBox(next+bytes.length<=data.length,'hint atlas exceeds OE0 reservation');
    const ptr=hintsGpu+next;
    bytes.copy(data,next);
    next=(next+bytes.length+3)&~3;
    const map=mode==='off'?[14,8,8,2]:[14,2,3,8];
    data.writeUInt16LE(108,descAt);
    data.writeUInt16LE(187,descAt+2);
    data.writeUInt32LE(ptr,descAt+4);
    data.writeUInt16LE(w,descAt+8);
    data.writeUInt16LE(h,descAt+10);
    for(let j=0;j<4;j++)data.writeUInt16LE(map[j]??255,descAt+12+j*2);
    descAt+=20;
  }
  requireBox(descAt===128 && next<=data.length,'bad hint block layout');
  data.writeUInt32LE(next,4);
  return data.subarray(0,next);
}

export function filmBoxOps(oe0OrBlocks,label,compile){
  const oe0=Array.isArray(oe0OrBlocks)?oe0OrBlocks[0]:oe0OrBlocks;
  const oe1=Array.isArray(oe0OrBlocks)?oe0OrBlocks[1]:null;
  const offset=addr=>'0x'+(addr-base).toString(16);
  const room=oe0.subarray(reserve-base,end-base);
  requireBox(room.length===end-reserve && room.every(v=>v===255),'OE0 region already in use');
  const ids=oe0.subarray(0x6f332810-base,0x6f332840-base);
  const art=filmBoxArt(label);
  for(const [i,j] of [0,1,2,4,3,5,6,7,8,9,10,11].entries())
    requireBox(ids.readUInt16LE(4*j+2)===art.readUInt16LE(76+104*i),'Fn resource table changed');
  const hintData=filmBoxHints();
  const hintRoom=oe0.subarray(hintsBase-base,hintsBase-base+hintData.length);
  requireBox(hintRoom.length===hintData.length && hintRoom.every(v=>v===255),'OE0 hint region already in use');
  const symbols=[
    'draw_label = 0x6f37e7c9;', 'resolve_page = 0x6f200057;',
    'clear_job = 0x6f529de5;', 'submit_job = 0x6f529c93;',
    'commit_clut = 0x6f51c668;', 'clut_return = 0x6f518c5d;',
    'get_info = 0x6f34ca1e;',
    'check_ok = 0x6f332b3d;', 'check_no = 0x6f332b82;',
    'enter_ret = 0x6f332be8;', 'exit_ret = 0x6f332c1c;',
    'osd_exec_cont = 0x6f52de73;',
    'lut_rom = 0x'+FILM8.lut.toString(16)+';',
    'clut_rom = 0x'+FILM8.clutRom.toString(16)+';',
    'rail_rle = 0x'+(assets+2304).toString(16)+';',
    'builtin_rom = 0x'+art.readUInt32LE(1324).toString(16)+';',
    'hints_rom = 0x'+FILM8.hintsDesc.toString(16)+';',
    'rail_ram = 0x'+FILM8.railRam.toString(16)+';',
    'init_flag = 0x'+FILM8.initFlag.toString(16)+';',
    'filmbox_off = 0x'+FILM8.offFlag.toString(16)+';',
    'filmbox_stock = 0x'+FILM8.stockMode.toString(16)+';',
    'filmbox_ok_hold = 0x'+FILM8.okHold.toString(16)+';',
    'filmbox_fn_seen = 0x'+FILM8.fnSeen.toString(16)+';',
    'filmbox_open = 0x'+FILM8.openFlag.toString(16)+';',
    'filmbox_dirty8 = 0x'+FILM8.dirty8.toString(16)+';',
    'filmbox_saved_ctrl = 0x'+FILM8.savedCtrl.toString(16)+';',
    'builtin_ram = 0x'+FILM8.builtinRam.toString(16)+';',
    'filmbox_page_elem = 0x'+FILM8.pageElem.toString(16)+';',
    'filmbox_val_elem = 0x'+FILM8.valElem.toString(16)+';',
    'filmbox_empty_elem = 0x'+FILM8.emptyElem.toString(16)+';',
  ].join('\n    ');
  const program=compile(offset(entry),symbols);
  requireBox(program.length>0&&program.length<=end-entry,'code exceeds reservation');
  const call=Buffer.from('dd00000000f018','hex');
  call.writeInt32LE(entry-hook,1);
  const cjmp=Buffer.from('dc00000000','hex');
  cjmp.writeInt32LE(clutEntry-clutHook,1);
  const jmpTo=(from,to,len)=>{
    const b=Buffer.alloc(len,0xcb);
    b[0]=0xdc;
    b.writeInt32LE(to-from,1);
    return b.toString('hex');
  };
  const unused=(addr,data,note)=>({block:0,offset:offset(addr),
    expect_sha256:sha256(Buffer.alloc(data.length,255)),new:data.toString('hex'),note});
  // Reserve block at 0x6f334200:
  //   +0x00: 12-item Info 71 Fn assignment list (appends 175 = Film Box before 2000 = OFF)
  //   +0x20: Standalone Film Box screen element (gui=185 centered film label + op=0 terminator;
  //          no gui=218 right gray sidebar or opaque bottom bar!)
  const fnMeta=Buffer.alloc(0x50,0xff);
  [362,162,121,2123,129,33,2097,178,418,174,FILM8.fnValue,2000].forEach((v,i)=>fnMeta.writeUInt16LE(v,i*2));
  Buffer.from('0800b900a000d60000000000d0070d00ff01ff020c28336f','hex').copy(fnMeta,0x20);
  fnMeta.fill(0,0x38,0x50);
  const ops=[
    {block:0,offset:offset(hook),expect:'ddb8aa0000f018',new:call.toString('hex'),
      note:'Preserve value-label call and add the standalone Fn Film Box'},
    {block:0,offset:offset(clutHook),expect:'cd103ae00c',new:cjmp.toString('hex'),
      note:'Preserve OM-3 8-bit CLUT slots 80..255 during Fn Film Box display commits'},
    {block:0,offset:offset(0x6f4a4804),expect:'600f336f000000001600',new:'0042336f000000001800',
      note:'Info 71 Fn list: add standalone Film Box (175) alongside Picture Mode (174)'},
    {block:0,offset:offset(0x6f331008),expect:'0100000096000000c8020000',new:'01000000af000000c8020000',
      note:'Info 71 Custom Menu summary entry for Film Box (175)'},
    {block:0,offset:offset(0x6f3f51a0),expect:'da02',new:'4e01',
      note:'Info 71 summary text ID 334 (Film Box)'},
    {block:0,offset:offset(0x6f331078),expect:'96001106',new:'af001106',
      note:'Info 71 Fn dialog title entry for Film Box (175)'},
    {block:0,offset:offset(0x6f42a006),expect:'da02',new:'4e01',
      note:'Info 71 Fn dialog title text ID 334 (Film Box)'},
    {block:0,offset:offset(0x6f3341c0),expect:'96001d06',new:'af001d06',
      note:'Info 71 Fn dialog hint entry for Film Box (175)'},
    {block:0,offset:offset(0x6f429d36),expect:'da02',new:'4d01',
      note:'Info 71 Fn dialog hint text ID 333 (Fn opens Film Box)'},
    {block:0,offset:offset(0x6f33417c),expect:'96001106',new:'af000f06',
      note:'Info 71 Fn dialog icon entry for Film Box (175)'},
    {block:0,offset:offset(0x6f429fd4),expect:'0300da02b20047000000000022000000ffffff0600000000',
      new:'030044053a0047000000000022000000ffffff0700000000',
      note:'Info 71 Fn dialog icon element for Film Box (175)'},
    {block:0,offset:offset(0x6f3341e5),expect:'fac8ae00c9048a2388df8008ffffffffffff',
      new:'fac8ae00c808fac8af00c9048a2388df8008',
      note:'Info 71 badge callback accepts both Picture Mode (174) and Film Box (175)'},
    {block:0,offset:offset(0x6f332b37),expect:'fac8ae00c947',new:jmpTo(0x6f332b37,entry+0x5c0,6),
      note:'Fn release check accepts both Picture Mode (174) and Film Box (175)'},
    {block:0,offset:offset(0x6f332be0),expect:'8002fc81547c476f',new:jmpTo(0x6f332be0,entry+0x5e0,8),
      note:'Swap to standalone Film Box display list only when Fn is bound to 175'},
    {block:0,offset:offset(0x6f332c14),expect:'800dfc81547c476f',new:jmpTo(0x6f332c14,entry+0x6a0,8),
      note:'Restore stock Picture Mode display list when standalone Film Box exits'},
    {block:0,offset:offset(0x6f52de6e),expect:'9252938272',new:jmpTo(0x6f52de6e,entry+0x780,5),
      note:'Suppress stock screen-39 gray side/bottom frame (resource 1531) only during standalone Film Box'},
    unused(hintsBase,hintData,'Film Box localized ON/OFF hold-OK hint bar bitmaps'),
    unused(reserve,fnMeta,'Info 71 12-item Fn list and clean standalone Film Box display elements'),
    unused(entry,program,'Film Box MN10300 GUI routine and standalone Fn screen switcher'),
    unused(assets,art,'Film Box 256-color OM-3 palette, rail, titles, counter and twelve faces'),
  ];
  if(oe1){
    const encodeAscii=(s,len)=>{
      const out=Buffer.alloc(len);
      out.writeUInt16LE(s.length,0);
      out.writeUInt16LE(1,2);
      out.write(s,4,'utf16le');
      return out.toString('hex');
    };
    for(const [off,len,text,note] of [
      [0x21d372,40,'FILM BOX','English Fn Film Box title (string 278)'],
      [0x21d34c,38,'Fn: FILM BOX','English Fn Film Box hint (string 277)'],
      [0x1eab8c,24,'FILM BOX','Japanese Fn Film Box title (string 278)'],
      [0x1eab64,40,'Fn: FILM BOX','Japanese Fn Film Box hint (string 277)'],
    ]){
      ops.push({block:1,offset:'0x'+off.toString(16),expect:oe1.subarray(off,off+len).toString('hex'),
        new:encodeAscii(text,len),note});
    }
  }
  return ops;
}
