// E068 Live Control preview. We submit commands ourselves to the real OSD
// routine. There is no emulated LCD controller or booted display task here.
// See Ilia/pen-ep-mods, research_notes/E-P1 art filters in PASM/live-control.md
// for element IDs, the seven-slot strip and the Picture Mode / ART icon mapping.
import { library } from '../../../firmware/src/ep1/library.mjs';
import { FILM8 } from '../../../firmware/src/ep1/film-box.mjs';
import { machine, B1 } from './ui-core.mjs';
import { textIds } from './ui.mjs';
import { blockProfile } from './firmware.mjs';
import { activeLabel,loadUiLanguage } from './language.mjs';
import { filmAtlas,filmJob,boundedBitmap } from './film-box.mjs';
import { readCard } from './ui.mjs';

const icons = [972,966,962,968,960,952,1348,1349,1350,1351,1352,1353];
const width = 960, height = 720, scale = 3;
const source = 'E068 OSD routine and ROM glyphs, host-composed Live Control preview (estimated layout and colors)';

function check(value, reason) {
  if (!value) throw Error(reason);
}

// Low nibble first. Each run has a 2-bit palette index and a length of 1..4.
// The 2,712 original Chinese-bank glyphs have no runs spanning two rows.
// Reject malformed jobs instead of wrapping pixels into the next row and
// hiding a display fault (or reading beyond the compressed bitmap).
export function paintGlyph({pointer, w, h, x, y}, read, palette, rect) {
  const dimensions = read(pointer+1);
  check(read(pointer+3) === 1 && w === 1 + (dimensions >> 4) + 16*read(pointer+2) &&
    h === 1 + read(pointer) + 256*(dimensions & 15), 'Unsupported E068 glyph format');
  let pos = 0;
  for (let i=0; pos < w*h; i++) {
    const run = read(pointer+4+(i>>1)) >> (4*(i&1)) & 15;
    const count = 1+(run&3), color = palette[run>>2];
    check(pos%w+count <= w, 'E068 glyph run crosses a scanline');
    for (let j=0; j<count; j++,pos++) {
      if (color !== undefined) rect(x+pos%w, y+Math.floor(pos/w), 1, 1, color);
    }
  }
}

function printer({blocks,core,limit,language,large=false}, trace) {
  const m = machine({blocks,core,limit});
  const {run,u32,mem,cpu:{R,A0}} = m;
  const {st16,st32,ld8,ld16} = mem;
  const style = 0x60010000, cmd = 0x60012000, job = 0x60020000, label = 0x60040000;
  const target = 0x60060000;
  // The common icon bank is linked 0x14a00 bytes higher than the language
  // bank's file offset base. Only the guest's private RAM is changed.
  mem.dbgWrite(B1+0x14a00+0x800, blocks[1].subarray(0x800,0x800+0x140de8));
  const locale=loadUiLanguage(mem,blocks[1],language);
  st32(0x6025c7e8,0x60030000);
  st16(cmd,22);
  st16(cmd+12,24); st16(cmd+14,40); // local origin, leave room for bearings
  st32(cmd+48,style);
  st16(style+20,large?1:0);
  let glyphs;
  const handlers = {
    0x6f200057: ['display target',0xc0,20,() => target],
    0x6f1a0644: ['draw buffer',0,4,() => { R[A0] = job; }],
    0x6f1a0653: ['release buffer',0x80,8,() => 0],
    0x6f1c0401: ['language setting',0xc0,12,id => {
      check(id === 34273,'Unexpected OSD setting');
      return locale;
    }],
    0x6f529c93: ['glyph submission',0,4,(d0,d1,a0) => {
      const x = ld16(a0+14), y = ld16(a0+16), pointer = u32(a0+20);
      const w = ld16(a0+24), h = ld16(a0+36);
      check(a0 === job && ld16(a0) === 1 && u32(a0+4) === target &&
        u32(a0+8) === width && u32(a0+40) === 4 && ld16(a0+34) === w &&
        w && h && w <= 64 && h <= 64 && pointer >= B1 &&
        pointer+4+Math.ceil(w*h/2) <= B1+blocks[1].length, 'Unexpected E068 OSD job');
      glyphs.push({x,y,w,h,pointer});
      return 0;
    }],
  };
  function draw(gui, x, y, palette, rect, center = false, name) {
    // The SD loader can rename a slot in the UI invocation. Mirror that
    // resolved UTF-16 entry only when this fresh machine needs the override.
    if (name !== undefined) {
      const entry = u32(0xafe5f110) + (gui-56)*16;
      const original = activeLabel(mem,gui-56);
      if (name !== original) {
        check(locale===1,'Only English SD labels can override menu records');
        check(typeof name === 'string' && name.length && name.length <= 32, 'Invalid menu label');
        st16(label,name.length); st16(label+2,1);
        mem.dbgWrite(label+4,Buffer.from(name+'\0','utf16le'));
        st32(entry,label);
        trace.labelOverride = true;
      }
    }
    st32(cmd+24,gui);
    glyphs = [];
    const result = run('OSD 22',0x6f52de5e,{a0:cmd,frame:8,mask:0x20,handlers});
    check(!result.d0 && glyphs.length,'E068 OSD returned no glyphs for GUI '+gui);
    const left = Math.min(...glyphs.map(g => g.x)), top = Math.min(...glyphs.map(g => g.y));
    const w = Math.max(...glyphs.map(g => g.x+g.w))-left;
    const h = Math.max(...glyphs.map(g => g.y+g.h))-top;
    if (center) { x -= Math.floor(w/2); y -= Math.floor(h/2); }
    trace.commands.push({gui,x,y,w,h,glyphs:glyphs.length});
    for (const g of glyphs) {
      paintGlyph({...g,x:x+g.x-left,y:y+g.y-top},ld8,palette,rect);
    }
  }
  const element = (id, row=0) => {
    const p = u32(0x6f45aa0c+4*id)+24*row;
    return Array.from({length:12},(_,i) => ld16(p+2*i));
  };
  return {draw,element,ld16,execution:m.trace,m};
}

// The isolated menu has no display task. Execute the *installed* call
// site, emulating only the page services and the already drawn label.
// The application probe instead runs all these services from reset.
function drawBox(m,atlas,cursor,rect) {
  const {mem,run}=m, jobs=[];
  const hook=0x6f373d11, descriptor=FILM8.valElem;
  const table=mem.ld32(descriptor+20)>>>0;
  const row=[0,1,2,4,3,5,6,7,8,9,10,11][cursor-1];
  const resource=mem.ld16(table+6+row*4);
  mem.st16(0x60244c16,174);
  mem.st32(0x6f477c54,2);
  mem.st32(FILM8.openFlag,0x46424f58);
  const target=0xaf03fc00, target8=0xaeeee400;
  mem.st32(0x60256a6c,0x27);
  mem.st32(0x60256a88,target8-4*320); // include realistic factory LCD pan offset
  const regs=new Map();
  let lookup;
  // Approximate RGB equivalents of the 0x9be00300 palette from Fn
  // application startup. No new palette entries are installed on camera.
  const color=[undefined,0x000000,0xfefefe,0xff4b00,0x00ff00,0x0002f8,
    0x000000,0xfefefe,0x7c8389,0x282e2c,0x181e1c,0xfdfba4,0xf8f000,0x968f00,0x000000,0x8f90ad];
  const ycbcrRgb=word=>{
    const y=word&255,cb=((word>>8)&255)-128,cr=((word>>16)&255)-128;
    const cl=v=>Math.max(0,Math.min(255,Math.round(v)));
    return (cl(y+1.402*cr)<<16)|(cl(y-.344136*cb-.714136*cr)<<8)|cl(y+1.772*cb);
  };
  mem.setStub({
    read(addr){
      throw Error('Unmodelled Film Box MMIO read at 0x'+addr.toString(16));
    },
    write(addr,val){
      if(addr>=0x9be00400 && addr<0x9be00800){regs.set(addr,val>>>0);return}
      throw Error('Unmodelled Film Box MMIO write at 0x'+addr.toString(16));
    },
  });
  try {
    run('Fn Film Box',hook,{start:hook,end:hook+7,d0:0x1201,d1:resource,a2:descriptor,handlers:{
      0x6f37e7c9:['existing label',0xf0,24,()=>0],
      0x6f200057:['resolve Fn page',0xc0,20,page=>page===0x1201?target:0],
      0x6f529c93:['Film Box submission',0,4,(_d0,_d1,a)=>{
        if(mem.ld16(a)===3){
          const p=mem.ld32(a+20)>>>0;
          check(p===FILM8.lut,'Unexpected Film Box LUT pointer');
          lookup=Uint8Array.from({length:256},(_,i)=>mem.ld8(p+i));
          return 0;
        }
        const item=filmJob(atlas,mem,a);
        check(item && (item.mode===undefined || item.mode===cursor),'Film Box selection mismatch');
        if(item.indexed){
          check(lookup,'Missing 8-bit Film Box LUT');
          const read=boundedBitmap(item,mem.ld8);
          check(mem.ld32(item.pointer)===((7<<24)|((item.w-1)<<12)|(item.h-1)),'Bad type-7 header');
          for(let j=0;j<item.h;j++)for(let i=0;i<item.w;i++){
            const idx=lookup[read(item.pointer+4+j*item.w+i)];
            const w=regs.get(0x9be00400+4*idx)??0;
            if((w>>>24)&15)rect(item.x+i,item.y+j,1,1,ycbcrRgb(w));
          }
        } else {
          paintGlyph(item,boundedBitmap(item,mem.ld8),item.colors.map(c=>color[c]),rect);
        }
        jobs.push(item.role);
        return 0;
      }],
    }});
  } finally {
    mem.setStub(null);
  }
  const expectRoles=mem.ld32(0xaf1b7f0c)===0x38424c46
    ?'title,rail,previous,current,next,count,hint'
    :'title,rail,previous,current,next,count';
  check(jobs.join(',')===expectRoles,'Incomplete Film Box frame');
  return jobs;
}

// Exercise individual ROM strings in either camera font size. No user
// strings or replacement glyphs are supplied by the host.
export function measureMenu({blocks,core,language,large=false},indices) {
  check(blockProfile(blocks)==='2.6','Expected verified 2.6 resources');
  const trace={commands:[]};
  const {draw}=printer({blocks,core,language,large,limit:4_000_000},trace);
  for (const index of indices) {
    check(Number.isInteger(index) && index>=0 && index<674,'Invalid E068 string index');
    draw(index+56,0,0,[undefined,0,1,2],()=>{});
  }
  return trace.commands;
}

export async function lcd({blocks,core,options,state,luma,looks,omCard,limit,language,fn=false}) {
  const trace = {commands:[],labelOverride:false};
  try {
    if (state?.screen !== 'pictureMode') return {reason:'No E068 Picture Mode screen'};
    const profile = blockProfile(blocks);
    check(profile,'Unverified E068 code and language blocks');
    check(luma === undefined || luma instanceof Uint8Array && luma.length === 320*240,
      'Expected a 320x240 Uint8Array luma plane');
    const {cursor} = state;
    check(options?.length === (profile === '2.6' ? 12 : 6) && Number.isInteger(cursor) &&
      options[cursor-1]?.id === cursor,'Invalid Picture Mode cursor or option count');
    const card=profile==='2.6' && (looks?.some(Boolean) || omCard?.['LOOKS.BIN']);
    const {draw,element,ld16,execution,m} = printer({blocks,core,limit:limit??(card?6_000_000:1_000_000),language},trace);
    if(card)readCard(m,looks,omCard);
    if(state.roll!==undefined){
      check(fn && card && (cursor>=7 || state.off) && Number.isInteger(state.roll) && state.roll>=1 && state.roll<=20 &&
        m.mem.ld8(0xaf1b7f00)===1 && m.mem.ld8(0x6f332c0d)===0xdc &&
        0x6f332c0d+Buffer.from(m.mem.dbgRead(0x6f332c0e,4)).readInt32LE()===library.entry,'Invalid library preview');
      m.mem.st32(0xaf1b7f0c,0x38424c46);
      m.mem.st32(FILM8.offFlag,state.off?1:0);
      m.mem.st32(library.cursor,state.roll-1);
      m.mem.st32(0xaf1b7f1c,cursor);
      m.run('Fn preview',library.entry+0x400,{mask:0xf0,frame:20});
      const n=m.mem.ld16(library.preview);
      check(n>0 && n<=15 && Buffer.from(m.mem.dbgRead(library.preview+4,n*2)).toString('utf16le')===state.rollName,
        'Library name mismatch');
      trace.roll=state.roll;
      trace.off=!!state.off;
    }
    const atlas=fn && profile==='2.6' && filmAtlas(blocks[0],m.mem);
    const rgba = new Uint8Array(width*height*4);
    function rect(x,y,w,h,rgb) {
      for (let j=Math.max(0,y*scale); j<Math.min(height,(y+h)*scale); j++) {
        for (let i=Math.max(0,x*scale); i<Math.min(width,(x+w)*scale); i++) {
          const p = 4*(j*width+i);
          rgba[p] = rgb>>16; rgba[p+1] = rgb>>8; rgba[p+2] = rgb; rgba[p+3] = 255;
        }
      }
    }
    // Adapt the stock seven-slot WB template to Picture Mode. These are
    // display-list coordinates in a 320x240 grid. Palette and scroll choice
    // come from the host, with a dark backdrop in place of a sensor frame.
    const text = [undefined,0x000000,0xb7c3cf,0xffffff];
    const active = [undefined,0x131313,0xffd654,0xffdf47];
    const title = element(4435), value = element(2948);
    const slots = element(2784,2), box = element(2784,3), arrows = element(2784,5);
    const count = slots[6], step = slots[4];
    check(title[1] === 424 && value[1] === 185 && slots[1] === 189 && count === 7 &&
      box[1] === 190 && arrows[1] === 217,'Unexpected Live Control elements');
    const first = Math.max(0,Math.min(cursor-1-Math.floor(count/2),options.length-count));
    if (luma) {
      for (let i=0; i<luma.length; i++) rect(i%320,Math.floor(i/320),1,1,luma[i]*0x10101);
    } else rect(0,0,320,240,0x171d24);
    if (!atlas) draw(title[1],title[2],title[3],text,rect);
    const name = state.roll ? state.rollName : options[cursor-1].name;
    draw(textIds[cursor-1]+56,atlas?ld16(FILM8.valElem+4):value[2],atlas?ld16(FILM8.valElem+6):value[3],active,rect,true,state.roll?undefined:name);
    function strip(id,x,y,palette) {
      for (let i=0; i<5; i++) {
        const [op,gui,dx,dy,w,h] = element(id,i);
        if (op === 3) draw(gui,x+dx,y+dy,palette,rect);
        else if (op === 7) rect(x+dx,y+dy,w,h,palette[i===2 ? 3 : 1]);
        else check(op === 6,'Unsupported strip element');
      }
    }
    if (!atlas) {
      strip(element(2784,1)[1],0,0,[undefined,0x848b91,0x283039,0x343d46]);
      strip(box[5],box[2]+(cursor-1-first)*step,box[3],[undefined,0xf6cc26,0x705200,0x966900]);
      for (let i=first; i<Math.min(first+count,options.length); i++) {
        draw(icons[i],slots[2]+(i-first)*step,slots[3],text,rect,true);
      }
      const arrow = arrows[10]+arrows[11]*65536;
      if (first) draw(ld16(arrow),arrows[2],arrows[3],text,rect);
      if (first+count < options.length) draw(ld16(arrow+2),arrows[4],arrows[5],text,rect);
    }
    if (atlas) trace.filmBox=drawBox(m,atlas,cursor,rect);
    return {width,height,rgba,source,nativeFramebuffer:false,name,cursor,background:luma?'input luma':'solid',
      trace:{...trace,instructions:execution.instructions,standins:execution.standins}};
  } catch (err) {
    return {reason:err.message ?? 'E068 OSD memory fault'};
  }
}
