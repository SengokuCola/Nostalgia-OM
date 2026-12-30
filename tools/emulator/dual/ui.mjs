// E068 function-level fixtures. See Ilia/pen-ep-mods builds/e-p1-v26.json,
// docs/specs/issue-28-fn-builder.md and the SD loader and peaking research notes.
// No booted GUI task or physical key scanner is assumed here.
import { machine, hex, WAIT } from './ui-core.mjs';
import { blockProfile } from './firmware.mjs';
import { activeLabel,loadUiLanguage } from './language.mjs';
const PM = 174, TABLE = 0x6f4a4328, CONTEXT = 0x60244248;
export const textIds = [586,587,408,590,409,180,61,58,60,62,63,59];

function check(condition, reason) {
  if (!condition) throw Error(reason);
}

function settings({run, u32, mem:{st32,st16,st8}}, patched, saved, fnAssignment) {
  // Normally initialized by the PRM and menu tasks. Create backing storage for
  // the parameter index, and link the Picture Mode descriptor in its bucket.
  for (let i = 0; i < 4096; i++) st32(0x60192118 + 8*i, 0x60100000 + 128*i);
  // The MODE record address and length are checked against application
  // boot RAM in library.test.mjs. Replay only the two owned words.
  st32(0x601963fc,0x138885d4);
  st32(0x60196400,0x601d5adc);
  st32(0x601da7f4,saved?.[0]??0);
  st32(0x601da7f8,saved?.[1]??0);
  st32(0x60242ab4 + 4*(PM & 127), 0x60310100);
  st32(0x60310100, TABLE);
  const info = (id, value) => value === undefined ?
    run('getInfo', 0x6f34ca1e, {d0:id, mask:0xc0, frame:12}).d0 :
    run('setInfo', 0x6f34ca65, {d0:id, d1:value, mask:0xe0, frame:16}).d0;
  const fnVal = fnAssignment ?? (patched && u32(0x6f4a4804) === 0x6f334200 ? 175 : PM);
  for (const [id,value] of [[PM,patched ? 7 : 1],[71,fnVal],[34,3],[412,5]]) info(id,value);
  st8(0x60100000 + 128*0xc01, 3); // PRM 0xc011, exposure mode in P/A/S/M range
  st16(CONTEXT+6, 1);
  st32(CONTEXT+8, 0x6f4b18a0);
  st16(0x60240fc4, 10);
  st16(0x60243e58, 2000);
  return info;
}

// Capture the bytes *returned by the guest* to the original LUT1 validator.
// Keep them out of JSON traces. tone() checks RAM against this snapshot.
export const importedLuts=new WeakMap();
const cardServices=new WeakMap();

export function readCard({run,u32,string,cpu,mem:{ld8,ld16,st8,st16,st32}},looks=[],omCard={}) {
  const sd = [];
  let requestAddress;
  st16(0x602090cc, 1); // mounted
  const handlers={
    0x6f1bc9e7: ['read-only SD service', 0xf0, 76, (d0,d1,request) => {
      const file=string(u32(request+16),11),dir=string(u32(request+12),11);
      const dest=u32(request+20),size=u32(request+28);
      check(d0===0x22660ea5 && d1===114 && ld16(request+4)===1 &&
        u32(request+8)===0xffffffff && u32(request+24)===Math.ceil(size/512),'Unexpected E068 SD request');
      const om=dir==='OM3MOD     ';
      if(om || (dir==='LOOKS      ' && file==='SLOTS   TXT')){
        const path=file.slice(0,8).trimEnd()+'.'+file.slice(8);
        const target=!om?[0xaf639e00,19]:
          file==='LOOKS   BIN'?[0xaf634000,22128]:
          file==='PHYS    BIN'?[0xaf639800,1312]:
          /^P[01][0-9]     Y33$/.test(file)?[0xaf63a000,20416]:null;
        check(target && dest===target[0] && size===target[1],'Unexpected OM file request: '+path);
        const bytes=omCard[path];
        if(bytes==null)return 1;
        check(bytes instanceof Uint8Array,'Invalid OM file');
        const span=Math.min(u32(request+24),Math.ceil(bytes.length/512))*512;
        for(let i=0;i<span;i++)st8(dest+i,bytes[i]??0);
        st32(request+28,bytes.length);
        return 0;
      }
      const slot = sd.length+1;
      check(dir==='LOOKS      ' && slot<=6 && file==='ART'+slot+'    LUT' &&
        dest===0xaf1b4400 && size===1024,'Unexpected E068 SD request');
      requestAddress=request;
      const bytes = looks[slot-1];
      sd.push({slot, file:'LOOKS/ART'+slot+'.LUT', bytes:bytes?.length ?? null, loaded:false, rejected:false});
      if (bytes == null) return 1;
      check(bytes instanceof Uint8Array && bytes.length <= 1024, 'Invalid virtual SD slot');
      bytes.forEach((v,i) => st8(0xaf1b4400+i,v));
      st32(request+28,bytes.length);
      return 0;
    }],
    // Observe the firmware's own accepted and rejected branches. Neither
    // handler changes flags, program counter or guest state.
    0x6f1b307d: () => {
      const s=sd.at(-1);
      if(s.bytes!==null || (cpu.R[0]&65535)!==0)return;
      const i=ld8(0xaf1b7f04+s.slot-1);
      check(i<20 && omCard['LOOKS.BIN'] && u32(requestAddress+28)===722,'Unexpected imported LUT');
      s.roll=i+1;
      const physical=ld8(0xaf1b7f01)===1 && ld8(0xaf639800+36+64*i)===1;
      s.file='OM3MOD/'+(physical?'P'+String(i).padStart(2,'0')+'.Y33':'LOOKS.BIN');
      s.bytes=722;
      importedLuts.set(s,Uint8Array.from({length:s.bytes},(_,j)=>ld8(0xaf1b4400+j)));
    },
    0x6f1b340e: () => { sd.at(-1).loaded = true; },
    0x6f1b3415: () => { sd.at(-1).rejected = true; },
  };
  cardServices.set(sd,handlers[0x6f1bc9e7][3]);
  run('SD loader',0x6f1b300c,{mask:0xf0,frame:20,handlers});
  check(sd.length === 6 && sd.every(s => Number(s.loaded) + Number(s.rejected) === Number(s.bytes !== null)),
    'Incomplete SD loader trace');
  return sd;
}

function optionsFromROM({u32,mem}, patched) {
  const {ld16}=mem;
  const list = u32(TABLE+4), stride = ld16(TABLE+14);
  const count = ld16(TABLE+12)/stride;
  check(stride === 64 && count === (patched ? 12 : 6), 'Unexpected Picture Mode descriptor');
  return Array.from({length:count}, (_,i) => {
    const id = u32(list+i*stride);
    check(id === i+1,'Bad Picture Mode id');
    const name = activeLabel(mem,textIds[id-1]);
    return {id,name};
  });
}

// The display and timer tasks do not run in this fixture. Acknowledge the
// firmware's display request and supply UI messages at the RTOS receive ABI.
// Button IDs follow the stock key table (pen-ep-mods issue 29, section 2).
function openMenu({run,u32,cpu:{R,A0},mem:{ld8,ld16,st8,st16,st32}}, fn, keys, out) {
  const entry = {fnPostedOK:false, submissions:0, dispatch:[], writes:[], returned:false};
  // The OK shortcut enters the Super Control Panel, then activates the
  // preselected Picture Mode tile with an extra press and release.
  const initial = fn ? [] : [0x02000004,0x02010004];
  entry.path = fn ? 'Fn Live Control' : 'Super Control Panel + OK on Picture Mode';
  const dial = 0x02030041, subDial = 0x02030040;
  const presses = {up:0x02000005,down:0x02000006,left:0x02000007,right:0x02000008,ok:0x02000004,ok_hold:0x02000004,fn_close:0x0200000d,fn_stray_up:0x0201000d,menu:0x02000085,shutter:0x02000100,
    'main+1':dial,'main-1':dial,'sub+1':subDial,'sub-1':subDial};
  const moves = new Set(['up','down','left','right','main+1','main-1','sub+1','sub-1']);
  let heap = 0x60320000, display = false, pending = [], next = 0, turned = false;
  const allocate = size => {
    const ptr = heap;
    heap += Math.ceil(size/8)*8;
    check(heap <= 0x60400000, 'Menu scratch allocation overflow');
    for (let i=ptr; i<heap; i+=4) st32(i,0);
    R[A0] = ptr;
    return ptr;
  };
  const preview = () => ld8(u32(0x60192118 + 8*0x948)); // PRM 0x9481
  let sdResponse;
  const receive = (queue,d1,request) => {
    if(sdResponse && queue===sdResponse.queue){
      check(u32(request+4)===12,'SD response length');
      st16(u32(request),sdResponse.status);
      sdResponse=undefined;
      return 12;
    }
    if (queue !== 0x221816d4 || u32(request+8) !== 0xffffffff) return -2;
    const ptr = u32(request);
    check(u32(request+4) === 12 && ptr >= 0x60300000 && ptr <= 0x60310000, 'Unexpected GUI mailbox');
    let message;
    if (display) {
      message = 0xf0000000;
      display = false;
    } else if (initial.length) {
      message = initial.shift();
    } else if (pending.length) {
      message = pending.shift();
      if (!pending.length && keys[next-1] !== 'ok')
        out.events.push({key:keys[next-1],action:keys[next-1]==='ok_hold'?'toggle':'move',...out.state,cursor:preview()});
    } else {
      if (fn) entry.item = ld16(0x60244c16);
      check(entry.item === PM, 'Firmware did not enter Picture Mode');
      if (turned) {
        out.events.push({key:keys[next-1],action:'move',...out.state,cursor:preview()});
        turned = false;
      }
      if (!next) {
        out.state = {...out.state,screen:'pictureMode',cursor:preview()};
        out.events.push({key:fn?'fn':'ok',action:'open',...out.state});
      }
      while (next < keys.length && !Object.hasOwn(presses,keys[next])) {
        out.events.push({key:keys[next++],action:'ignored',...out.state,cursor:preview()});
      }
      if (next === keys.length) return WAIT;
      const key = keys[next++];
      message = presses[key];
      if (key === 'left' || key === 'right' || key === 'up' || key === 'down') pending.push(message | 0x10000);
      // Include realistic background display/status events during OK press & hold
      // so the simulator catches any regression where background ticks cancel OK hold.
      if (key === 'ok') pending.push(0x04020061, message | 0x10000);
      if (key === 'ok_hold') pending.push(0x04020061, 0x03010006, 0x04020061, 0x02010004);
      if (key === 'fn_close') pending.push(0x0201000d);
      if (message === dial || message === subDial) {
        const base = message === dial ? 0x601e59ac : 0x601e5990;
        const table = message === dial ? 0x6f2dc25c : 0x6f2dc254;
        check(u32(table) === message && !u32(base), 'Unconsumed dial events');
        st16(key.endsWith('+1') ? base + 2 : base, 1);
        turned = true;
      }
    }
    // Button state backing the stock held-key routine 0x6f354310. The arrow
    // bits are active high and OK is active low. 0x85 is an observed back
    // event. The corresponding physical button has not been confirmed.
    if (message !== 0xf0000000) {
      st16(0x601e5ce0,message === presses.right ? 32 : message === presses.left ? 64 : message === presses.menu ? 4 : 0);
      st8(0x601e5d48,message === presses.ok ? 0 : 2);
    }
    st32(ptr,0);
    st32(ptr+4,message);
    st32(ptr+8,0);
    return 12;
  };
  const submit = (d0,d1,a0) => {
    entry.submissions++;
    if (!entry.osd) {
      entry.descriptor = u32(0x6f477c54);
      entry.osd = {address:hex(0x6f52de5e),command:ld16(a0),width:ld16(a0+16),height:ld16(a0+18)};
    }
    return 0;
  };
  const handlers = {
    0x6f1a04c5: ['send message', 0x80, 8, (queue,d1,a0) => {
      if(queue===0x22660ea5 && u32(u32(a0)+8)===114){
        const msg=u32(a0);
        sdResponse={queue:u32(msg),status:cardServices.get(out.sd)(queue,114,u32(msg+12))};
        entry.cardReads=(entry.cardReads??0)+1;
      }
      if (fn && queue === 0x221816d4 && u32(u32(a0)+4) === 0x02000004) entry.fnPostedOK = true;
      return 0;
    }],
    0x6f1a04ba: ['RTOS receive', 0x80, 8, receive],
    0x6f1a0441: ['delay', 0, 4, () => 0],
    0x6f1a0551: ['lock', 0x80, 8, () => 0],
    0x6f1a055f: ['unlock', 0, 4, () => 0],
    0x6f1a0682: ['large pool allocation', 0, 4, () => allocate(4096)],
    0x6f1a0691: ['large pool release', 0x80, 8, () => 0],
    0x6f1a0644: ['message allocation', 0, 4, () => allocate(128)],
    0x6f1a0653: ['message release', 0x80, 8, () => 0],
    0x6f21a900: ['lens service', 0, 4, () => 0],
    0x6f34fbc9: ['refresh service', 0, 4, () => 0],
    0x6f52f24a: ['display synchronization', 0, 4, () => 0],
    0x6f52f253: ['display completion', 0x80, 8, () => 0],
    0x6f52de5e: ['OSD submission',0x20,8,submit],
    0x6f34ad3a: () => { display = (R[0]>>>0) === 0xf0000000; },
    0x6f3911bd: () => { entry.dispatch.push(hex(R[0])); },
    0x6f3cfb9c: () => { entry.dispatch.push(hex(R[0])); },
    0x6f3cfa57: () => { entry.item = R[1] & 0xffff; },
    0x6f1b340e: () => {
      const slot=(R[A0+3]-0x6f1b4100)/44, roll=u32(0xaf1b7f14);
      check([0,2,3,5].includes(slot) && roll<20,'Invalid library destination');
      const s=out.sd[slot];
      Object.assign(s,{roll:roll+1,bytes:722,loaded:true,rejected:false,
        file:'OM3MOD/'+(entry.cardReads?'P'+String(roll).padStart(2,'0')+'.Y33':'LOOKS.BIN')});
      importedLuts.set(s,Uint8Array.from({length:722},(_,i)=>ld8(0xaf1b4400+i)));
      entry.installed=roll+1;
    },
    0x6f394801: () => { if (R[0] === PM) entry.writes.push(u32(R[A0])); },
  };
  if (fn) {
    const result = run('Fn release',0x6f3b7a3c,{frame:0,a0:CONTEXT,stack:[CONTEXT],handlers});
    check(result.d0 === 0 && entry.fnPostedOK && ld8(0xaf1b4aa0) === 0x5a,
      'Fn did not arm the menu and post OK');
  }
  const result = run(entry.path,0x6f3c6dc7,{frame:0,a0:CONTEXT,handlers});
  entry.returned = !result.waiting;
  entry.menuReturn = result.d0 >>> 0;
  entry.preview = preview();
  const close = ['ok','fn_close','menu','shutter'].includes(keys.at(-1));
  check(entry.returned === close && next === keys.length, 'Menu loop did not consume the expected input');
  const lastClose = keys.at(-1) === 'ok' ? [hex(0x02000004), hex(0x02010004)]
    : keys.at(-1) === 'fn_close' ? [hex(0x0201000d)]
    : [hex(presses[keys.at(-1)])];
  if (close) check(u32(0x6f477c54) === 13 && lastClose.includes(entry.dispatch.at(-1)),
    'Menu close event or restored descriptor missing');
  const expected=keys.filter(k=>moves.has(k)).length;
  const holds=keys.filter(k=>k==='ok_hold').length;
  if(fn && u32(0xaf1b7f18)<7 && entry.writes.length>expected && entry.writes[0]>=7)
    entry.initialWrite=entry.writes.shift();
  if(fn && close && entry.writes.length>expected && u32(0xaf1b7f0c)===0){
    entry.finalWrite=entry.writes.pop();
    check(entry.finalWrite===preview(),'Library commit or rollback failed');
  }
  check(!turned && !u32(0x601e59ac) && entry.writes.length >= expected && entry.writes.length <= expected + holds,
    'Picture Mode write missing from the firmware loop');
  const {osd} = entry;
  check(osd?.command === 12 && osd.width === 960 && osd.height === 720, 'Unexpected first OSD command');
  check(entry.descriptor === (fn ? 2 : 13), 'Unexpected menu descriptor after OK');
  return entry;
}

function navigate(m, info, patched, keys, out) {
  const snapshot = () => {
    const selected = info(PM), name = out.options[selected-1]?.name;
    check(name, 'Picture Mode value outside the menu');
    return {screen:'live',selected,cursor:selected,name};
  };
  out.events = [];
  out.state = snapshot();
  for (let i=0; i<keys.length; i++) {
    const fn = keys[i] === 'fn' && patched;
    if (!fn && keys[i] !== 'ok') {
      out.events.push({key:keys[i],action:'ignored',...out.state});
      continue;
    }
    // Seed a shooting context and pick the appropriate pre-existing layout.
    // Firmware code constructs the queues and owns all selection changes.
    info(412,fn ? 5 : 2);
    if (!fn) info(387,PM);
    m.run('initialize GUI queues',0x6f34b3d3);
    m.mem.st16(CONTEXT+6,1);
    m.mem.st16(0x601e5ce0,0);
    m.mem.st8(0x601e5d48,2);
    let end = i+1;
    while (end < keys.length && !['ok','fn_close','menu','shutter'].includes(keys[end])) end++;
    out.entry = openMenu(m,fn,keys.slice(i+1,end+1),out);
    if(out.entry.installed){
      out.options=optionsFromROM(m,patched);
      for(const s of out.sd)s.name=out.options[s.slot+5].name;
    }
    const preview = info(PM);
    check(preview === out.entry.preview && out.options[preview-1], 'Inconsistent Picture Mode preview');
    if (!out.entry.returned) {
      // The firmware applies the preview immediately. Keep the last confirmed
      // selection alongside the current preview while the picker is open.
      out.state.cursor = preview;
      if(fn && m.u32(0xaf1b7f0c)===0x38424c46 && m.u32(0xaf1b7f10)){
        const p=0xaf1b7fa0;
        out.state.roll=m.u32(0xaf1b7f14)+1;
        out.state.rollName=Buffer.from(m.mem.dbgRead(p+4,m.mem.ld16(p)*2)).toString('utf16le');
        out.state.off=m.u32(0xaf5e7fd0)!==0;
      }
      break;
    }
    i = end;
    out.state = snapshot();
    out.events.push({key:keys[i],action:keys[i] === 'ok' ? 'commit' : 'back',...out.state});
  }
  if (patched) {
    out.artCode = m.run('ART remap',0x6f1b2200,{d0:0xc011,mask:0xc0,frame:12}).d0;
  }
}

function overlay({run,map,u32,mem:{st8,st32}},info,luma) {
  info(264,1); info(30,2); info(399,0);
  st8(0x601f79a5,1); st8(0x601f79ad,1); st8(0x60266769,1); // MF, live, idle
  st32(0x6025d328,60); st8(0x6025b8ed,5); st8(0x6025b900,1);
  st32(0x6025d664,0);
  check(u32(0x6f595be0+8) === 0xae242800, 'Unexpected live-view buffer');
  const width = 320, height = 240;
  check(luma === undefined || luma instanceof Uint8Array && luma.length === width*height,
    'Expected a 320x240 Uint8Array luma plane');
  const image = map(0x6e242800,3840*height,0x1a00000,'live view fixture');
  const plane = map(0x6ee20000,width*height,0x1b00000,'indexed overlay');
  // The firmware samples the luma in a Y0/Y1/Cb/Cr buffer on a 3:1 grid.
  image.fill(128);
  const sample = (x,y) => 3840*y + 6*x - (x&1);
  for (let y=0; y<height; y++) for (let x=0; x<width; x++) {
    image[sample(x,y)] = luma ? luma[y*width+x] :
      x>=210 && x<274 && y>30 && y<100 ? 250 : (x+y)%27<13 ? 100 : 46;
  }
  let enabled = false;
  // The patch alternates frames. It computes the mask and installs the palette.
  for (let i=0; i<2; i++) run('peaking and zebra',0x6f1b5f00,{mask:0xf0,frame:20,handlers:{
    0x6f520f17: ['LCD plane enable',0xe0,16,(d0,d1) => {
      check(d0 === 2 && d1 === 0x1f01, 'Unexpected LCD plane request');
      enabled = true;
      st8(0x6025b909,2);
      return 0;
    }],
  }});
  const rgba = new Uint8Array(4*plane.length);
  let peaking = 0, zebra = 0;
  for (let i=0; i<plane.length; i++) {
    const index = plane[i];
    if (index === 2) peaking++;
    else if (index === 3) zebra++;
    else check(index === 0, 'Invalid overlay index');
    const color = index ? u32(0x6025d1cc+index*4) : image[sample(i%width,Math.floor(i/width))]*0x10101;
    rgba[4*i] = color; rgba[4*i+1] = color>>>8; rgba[4*i+2] = color>>>16; rgba[4*i+3] = 255;
  }
  if (!luma) check(enabled && peaking && zebra, 'Missing guest overlay output');
  return {width,height,peaking,zebra,rgba,enabled,
    source:(luma ? 'Input' : 'Synthetic')+' luma, firmware indexes and palette, host composition'};
}

export async function ui({blocks,core,keys=[],looks=Array(6).fill(null),omCard,limit=24_000_000,luma,language,savedRoll,initialMode,fnAssignment}) {
  const profile = blockProfile(blocks);
  if (!profile)
    return {status:'blocked',reason:'Unverified E068 code and language blocks'};
  const patched = profile === '2.6';
  const out = {profile};
  try {
    const m = machine({blocks,core,limit});
    loadUiLanguage(m.mem,blocks[1],language);
    out.trace = m.trace;
    const info = settings(m,patched,savedRoll,fnAssignment);
    if(initialMode!==undefined){
      check(Number.isInteger(initialMode)&&initialMode>=1&&initialMode<=(patched?12:6),'Invalid initial mode');
      info(PM,initialMode);
    }
    out.sd = patched ? readCard(m,looks,omCard) : [];
    out.options = optionsFromROM(m,patched);
    for (const s of out.sd) s.name = out.options[s.slot+5].name;
    navigate(m,info,patched,keys,out);
    if(patched)out.savedRoll=[m.u32(0x601da7f4),m.u32(0x601da7f8)];
    if (patched) out.overlay = overlay(m,info,luma);
    return {...out,status:'blocked', partial:{status:'passed'},
      reason:'Picture Mode routines executed with seeded settings and host key routing. Full GUI task and LCD scanout remain unverified.'};
  } catch (e) {
    const status = /instruction (budget exhausted|limit)/.test(e.message) ? 'blocked' : 'failed';
    return {...out,status,reason:e.message,partial:{status}};
  }
}
