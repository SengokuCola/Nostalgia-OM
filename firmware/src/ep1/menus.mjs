// E068 loads a single OE1 language region at a fixed address. Every pointer
// stays inside that region, irrespective of the language selected at boot.
import {readFileSync} from 'node:fs';
import {sha256} from '../../ep1_container.mjs';

export const origin = 0xafe5f100;
export const languages = {
  'zh-CN': {code:'CHS',id:5,start:0x2b87e0,table:0x39f954,font:4,spare:[0x70,0x7c,0x7e]},
  'zh-TW': {code:'CHT',id:6,start:0x3a23e0,table:0x491240,font:6,spare:[0x85,0x5d,0x80]},
};
export const filmIds = [61,58,60,62,63,59];
const json = file => JSON.parse(readFileSync(new URL(file,import.meta.url),'utf8'));
const ensure = (v,msg) => {if (!v) throw Error('E068 menu: '+msg)};
const hex = n => '0x'+n.toString(16);
const zeros = (b,lo,hi) => b.subarray(lo,hi).every(x=>x===0);

export function bank(data,lang) {
  const spec = languages[lang];
  ensure(spec && Object.hasOwn(languages,lang),'unsupported language '+lang);
  const {start,table,id,code,font} = spec;
  const base = origin-start, entry = (id+2)*16;
  const end = start+data.readUInt32LE(entry+4);
  ensure(data.readUInt32LE(entry)===start+0x40700020 && data.readUInt32LE(start)===id &&
    data.toString('ascii',start+4,start+7)===code && table+674*16===end && end<=data.length &&
    data.readUInt32LE(start+16)===base+table,'unexpected '+code+' directory');
  const ptr = (offset,n) => {
    const value = data.readUInt32LE(offset)-base;
    ensure(value>=start && value+n<=end,code+' pointer outside language region at '+hex(offset));
    return value;
  };
  const ids=ptr(start+28,12),fonts=ptr(start+24,24);
  const fontIds = [0,1,2].map(i=>data.readUInt32LE(ids+4*i));
  ensure(fontIds.join(',')===[1,font,font+1].join(','),'wrong font directory');
  const pageMap = (style,size) => {
    const j=fontIds.indexOf(style);
    ensure(j>=0 && (size===0||size===1),'missing font '+style);
    return ptr(fonts+8*j+4*size,1024);
  };
  const glyph = (style,size,ch) => {
    const unit=ch.charCodeAt(0);
    const map=pageMap(style,size);
    const page=ptr(map+(unit>>8)*4,2048);
    return page+8*(unit&255);
  };
  function read(index) {
    let p=ptr(table+16*index,2);
    const runs=[];
    for (let n=data.readUInt16LE(p);n;n=data.readUInt16LE(p)) {
      ensure(n<=96 && runs.length<16 && p+6+n*2<=end,'invalid text '+index);
      runs.push({font:data.readUInt16LE(p+2),text:data.toString('utf16le',p+4,p+4+n*2)});
      p+=4+n*2;
    }
    return runs;
  }
  return {...spec,base,end,ptr,pageMap,glyph,read};
}

// Each character page holds 256 8-byte records. Overlap only the all-zero
// suffix and prefix of two adjacent help-font pages. Both full 256-entry
// views must remain byte-identical. The vacated tail then belongs to the
// new bitmaps and strings. No new flash range or code hook is needed.
function storage(data,b,edit) {
  const plans=b.spare.flatMap(high=>[0,1].map(size=>({high,size})));
  const segments=[];
  return bytes=>{
    const n=(bytes.length+3)&~3;
    let segment=segments.find(s=>s.end-s.at>=n);
    if (!segment) {
      ensure(plans.length,'no more verified space for Chinese resources');
      const {high,size}=plans.shift();
      const map=b.pageMap(b.font+1,size);
      const at=map+4*high, old=b.ptr(at,2048);
      const pages=Array.from({length:256},(_,i)=>data.readUInt32LE(map+i*4)-b.base);
      ensure(pages.includes(old-2048) && pages.filter(x=>x===old).length===1,'unrecognised help page');
      let room=0;
      while (room<2048 && zeros(data,old-room-16,old-room) && zeros(data,old+room,old+room+16)) room+=16;
      ensure(room>=n && room<2048,'help font layout changed');
      const both=Buffer.from(data.subarray(old-2048,old+2048));
      edit(at,4,'help font page '+hex(high));
      edit(old-room,2048+room,'localized resources, '+hex(high)+' at size '+size);
      data.copy(data,old-room,old,old+2048);
      data.writeUInt32LE(b.base+old-room,at);
      data.fill(0,old+2048-room,old+2048);
      ensure(data.subarray(old-2048,old).equals(both.subarray(0,2048)) &&
        data.subarray(old-room,old-room+2048).equals(both.subarray(2048)),'page overlap changed a glyph');
      segment={at:old+2048-room,end:old+2048};
      segments.push(segment);
    }
    bytes.copy(data,segment.at);
    const address=b.base+segment.at;
    segment.at+=n;
    return address;
  };
}

function bitmap(bytes,h) {
  ensure(bytes.length>=5 && bytes[3]===1,'bad glyph header');
  const w=1+(bytes[1]>>4)+bytes[2]*16;
  ensure(w>0 && w<=h && bytes[0]+1===h && !(bytes[1]&15),'bad glyph dimensions');
  let pixels=0, i=0;
  for (;pixels<w*h && 4+(i>>1)<bytes.length;i++) {
    const n=1+((bytes[4+(i>>1)]>>((i&1)*4))&3);
    ensure(pixels%w+n<=w,'glyph run crosses a scanline');
    pixels+=n;
  }
  ensure(pixels===w*h && 4+Math.ceil(i/2)===bytes.length,'invalid glyph compression');
  return w;
}

function localize(data,lang,words,assets,mode2Label,edit) {
  const b=bank(data,lang), store=storage(data,b,edit);
  const {font,table}=b;
  // Neighbouring entries may themselves move during this pass.
  const offsets=Array.from({length:674},(_,i)=>data.readUInt32LE(table+16*i)-b.base);
  const lines = new Map([
    [368,words.pictureMode],[350,words.fn],[278,words.filmBox],[277,words.fnFilmBox],
    [451,words.peaking],[419,words.level],
    [418,words.zebra],[421,'W'],[422,'W:'+words.white],
    [534,'XPAN'],[535,'21:9'],[537,'5:4'],
    [586,words.vivid],[408,words.muted],[590,words.portrait],
    [636,words.vivid],[407,words.muted],[638,words.portrait],
    [456,b.read(409)[0].text],[457,b.read(180)[0].text],
  ]);
  ensure(words.films.length===6,'expected six ART labels');
  if (mode2Label!==undefined) {
    lines.set(587,mode2Label);
    lines.set(637,mode2Label);
  }
  for (const [id,label] of lines) {
    ensure(typeof label==='string' && label.length>0 && label.length<=24 && !/[\x00-\x1f]/.test(label),'invalid text '+id);
    const pointer=table+16*id;
    const start=b.ptr(pointer,6),limit=offsets[id+1];
    const parts=[];
    if ([407,456,457,636,637,638].includes(id)) {
      ensure(data.readUInt16LE(start)===1 && data.readUInt16LE(start+2)===70,'missing icon '+id);
      parts.push(data.subarray(start,start+6));
    }
    const name=(parts.length?' ':'')+label;
    for (const run of name.match(/[ -~]+|[^ -~]+/g)) {
      const style=run.charCodeAt(0)<128?1:id===350?font+1:font;
      for (const ch of run) for (const size of [0,1]) {
        const g=b.glyph(style,size,ch);
        if (data.readUInt32LE(g+4)) {b.ptr(g+4,4);continue}
        ensure(style===font && zeros(data,g,g+8) && assets[ch]?.[size],'missing '+lang+' glyph '+ch);
        const bytes=Buffer.from(assets[ch][size],'hex');
        const h=size?50:25, w=bitmap(bytes,h);
        edit(g,8,ch+' '+h+'px');
        data.writeUInt16LE(w,g);data.writeUInt16LE(h,g+2);
        data.writeUInt32LE(store(bytes),g+4);
      }
      const head=Buffer.alloc(4);
      head.writeUInt16LE(run.length);head.writeUInt16LE(style,2);
      parts.push(head,Buffer.from(run,'utf16le'));
    }
    const record=Buffer.concat([...parts,Buffer.alloc(2)]);
    ensure(limit>start && limit-start<128 && data.readUInt16LE(limit-2)===0,'unexpected text span '+id);
    if (record.length<=limit-start) {
      edit(start,limit-start,'text '+id);
      data.fill(0,start,limit);
      record.copy(data,start);
    } else {
      edit(pointer,4,'text pointer '+id);
      data.writeUInt32LE(store(record),pointer);
    }
    ensure(b.read(id).filter(r=>r.font!==70).map(r=>r.text).join('')===name,'record mismatch '+id);
  }
}

// Called only on verified BODY 2.6. Each range is guarded again on replay.
export function chineseMenuOps(original,mode2Label) {
  const data=Buffer.from(original), spans=[];
  const words=json('menus.json'),assets=json('glyphs.json');
  for (const lang of Object.keys(languages)) {
    localize(data,lang,words[lang],assets[lang],mode2Label,(offset,length,note)=>{
      spans.push({offset,length,note:lang+' '+note});
    });
  }
  return spans.sort((a,b)=>a.offset-b.offset).flatMap(({offset,length,note},i)=>{
    ensure(!i || offset>=spans[i-1].offset+spans[i-1].length,'overlapping resource edits');
    const before=original.subarray(offset,offset+length),after=data.subarray(offset,offset+length);
    if (before.equals(after)) return [];
    const guard=length>64?{expect_sha256:sha256(before)}:{expect:before.toString('hex')};
    return [{block:1,offset:hex(offset),...guard,new:after.toString('hex'),note}];
  });
}
