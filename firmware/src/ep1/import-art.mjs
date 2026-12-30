import {sha256} from '../../ep1_container.mjs';

const base=0x6f191420,entry=0x6f1b5000,end=0x6f1b5f00;
const tables=entry+0x200,atlas=0x6f334400;
const hex=x=>'0x'+x.toString(16);

// Type-7 (8-bit indexed) header and pointer to the row offsets, then (byte, shift)
// for each column. Two sentinel entries end a row and the whole image.
function samples(size,addr){
  const rows=8+size*2+2;
  const data=Buffer.alloc(rows+size*2+2,255);
  data.writeUInt32LE(7<<24|(size-1)<<12|(size-1),0);
  data.writeUInt32LE(addr+rows,4);
  for(let i=0;i<size;i++){
    const src=Math.floor((i+0.5)*48/size);
    data[8+2*i]=src>>2;
    data[9+2*i]=6-2*(src&3);
    data.writeUInt16LE(src*12,rows+i*2);
  }
  return data;
}

export function importArtOps(blocks,compile){
  const big=samples(48,tables),small=samples(32,tables+big.length);
  // Film Box rows start at +76 and each contains a 4-byte ID field
  // and five descriptors (rail, previous, current, next, count).
  const symbols=[
    ['big_samples',tables],['small_samples',tables+big.length],
    ['first_current',atlas+80+6*104+40],['wrap_previous',atlas+80+12*104+20],
  ].map(([name,addr])=>name+' = '+hex(addr)+';').join('\n    ');
  const room=blocks[0].subarray(entry-base,end-base);
  if(room.length!==end-entry || !room.every(v=>v===255))
    throw Error('E068 imported artwork: occupied code region');
  const gpu=blocks[0].subarray(0x6f63f000-base,0x6f645000-base);
  if(gpu.length!==6*4096 || !gpu.every(v=>v===255))
    throw Error('E068 imported artwork: occupied bitmap region');
  const code=compile(hex(entry-base),symbols);
  if(!code.length || code.length>tables-entry || tables+big.length+small.length>end)
    throw Error('E068 imported artwork: oversized program');
  const data=Buffer.concat([code,Buffer.alloc(tables-entry-code.length,255),big,small]);
  return [{block:0,offset:hex(entry-base),expect_sha256:sha256(room.subarray(0,data.length)),
    new:data.toString('hex'),note:'Convert OM3L artwork into two native Film Box bitmaps per ART slot'}];
}
