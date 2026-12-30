// E068 BODY 2.6. Reuse the existing per-shot buffered JPEG path. The
// live feed, RAW data, SD files and the Pin Hole map stay independent.
//
// Physical Film Engine v2 (pure MN10300 fixed-point, zero extra RAM):
//   1. Luminance-dependent film split-toning (split_cb[Y], split_cr[Y] from OM4H 3-ch neutral gamma + cb/cr tabs)
//   2. Chroma-to-luminance optical density (dy_cb[Cb] + dy_cr[Cr], neutral-centered)
//   3. 2D Eberhard developer adjacency (dual-radius edge + macro grid, bilinearly interpolated)
//   4. Full 3-channel C/M/Y dye-cloud grain (128x64 Y/Cb/Cr tile, 16-level smooth LookLab density envelope)
//   5. Uncapped soft-knee dual-radius film-base halation + smooth wide Fresnel bloom (2-pass tail for cinema stocks)
import {sha256} from '../../ep1_container.mjs';
// The loader skips OE0 from 0x6f5cc82c to 0x6f625200. Keep the
// program and every constant in the first read [6f1a0000,6f34a000).
const base=0x6f191420, entry=0x6f346800;
const hex=x=>'0x'+x.toString(16);
const clamp=(v,lo,hi)=>Math.max(lo,Math.min(hi,v));
export const still={tiles:0x6f4c0000,params:0x6f4d8000,setup:entry};

export function stillFilmOps(blocks,compile){
  const ops=[],rom=blocks[0];
  function free(at,size){
    const old=rom.subarray(at-base,at-base+size);
    if(old.length!==size || !old.every(v=>v===255))throw Error('E068 still area occupied at '+hex(at));
    return old;
  }
  function install(at,bytes,note){
    const old=free(at,bytes.length);
    ops.push({block:0,offset:hex(at-base),expect_sha256:sha256(old),new:bytes.toString('hex'),note});
  }
  // 6 * 16 KiB 3-ch grain tiles, 6 * 4 KiB profiles, 8 KiB line/setup scratch, three 256x192 grids.
  // Cached OE0 scratch. These buffers are never handed to the ISP or DMA.
  free(still.tiles,0x44000);
  const symbols={
    ...still,
    line_buf:0x6f4de000,
    eb_grid:0x6f4e0000,
    raw_grid:0x6f4e0000,
    blur_grid:0x6f4ec000,
    wide_grid:0x6f4f8000,
    roll_name:0xaf1b4400+706,
    lut_curve:0xaf1b4410,
    env_scale_lut:0x6f348800,
    env_tier:0x6f349000,
    clamp_table:0x6f349200,
    clamp_zero:0x6f349300,
    hal_env:0x6f349500,
    split_taper:0x6f349600,
    image:0xa1c0d260,
    art_slots:0x6f1b3980,
    make_map:0x6f1ed58f,
    map_return:0x6f56f9e0,
    apply_return:0x6f56f9f7,
    preview:0x6f56f682,
    soft_stock:0x6f56f765,
    soft_return:0x6f56f89f,
    grain_stock:0x6f56fa68,
    grain_err:0x6f56faca,
    grain_return:0x6f56fb1b,
  };
  const program=compile(hex(entry-base),Object.entries(symbols)
    .map(([k,v])=>k+' = '+hex(v)+';').join('\n    '));
  if(program.length<=0x400 || program.length>0x2000)throw Error('E068 still program size: '+program.length);
  install(entry,program,'OM4H v2 still physical film engine (split-tone, chroma-Y, Eberhard, 3-ch grain, halation)');

  // 1. 16-level smooth film grain envelope scale LUT (biased +64 -> u8 [0..127], eliminates extb in hot loop):
  //    env_scale_lut[tier*128 + (val+64)] = clamp(round(val * tier / 15), -64, 63) + 64
  const envScale=Buffer.alloc(16*128);
  for(let tier=0;tier<16;tier++){
    for(let idx=0;idx<128;idx++){
      const v=idx-64;
      envScale[tier*128+idx]=clamp(Math.round(v*tier/15),-64,63)+64;
    }
  }
  // 2. Per-luma envelope tier offset (0..1920 = tier<<7, u16): LookLab film density envelope
  //    sqrt(max(dn*(1-0.5*dn), 0.01)) / sqrt(0.5) with clean specular rolloff.
  const envTier=Buffer.alloc(512);
  const invPeak=1/Math.sqrt(0.5);
  for(let y=0;y<256;y++){
    const dn=y/255;
    const baseEnv=Math.sqrt(Math.max(dn*(1-0.5*dn),0.01))*invPeak;
    const hiRoll=Math.min(1,(255-y)/24);
    envTier.writeUInt16LE(clamp(Math.round(baseEnv*hiRoll*15),0,15)<<7,y*2);
  }
  // 3. Branchless 0..255 clamp table for signed inputs [-256..+511] (indexed from clamp_zero = clamp_table + 256).
  const clampTbl=Buffer.alloc(768);
  for(let i=0;i<768;i++)clampTbl[i]=clamp(i-256,0,255);
  // 4. Smooth highlight rolloff for halation luma (Q7 0..128): prevents harsh white clipping.
  const halEnv=Buffer.alloc(256);
  for(let y=0;y<256;y++)halEnv[y]=clamp(Math.round(Math.min(1,(255-y)/48)*128),0,128);
  // 5. Gentle shadow/highlight taper for neutral split-toning (Q7 0..128): pure black & clipped white stay neutral.
  const splitTaper=Buffer.alloc(256);
  for(let y=0;y<256;y++)splitTaper[y]=clamp(Math.round(Math.min(1,y/12,(255-y)/12)*128),0,128);

  install(symbols.env_scale_lut,envScale,'Still 16-level grain envelope scale LUT');
  install(symbols.env_tier,envTier,'Still LookLab grain density envelope tiers');
  install(symbols.clamp_table,clampTbl,'Still branchless 0..255 clamp table');
  install(symbols.hal_env,halEnv,'Still halation highlight shoulder envelope');
  install(symbols.split_taper,splitTaper,'Still split-toning shadow/highlight taper');

  function hook(at,old,to,note){
    const bytes=Buffer.alloc(old.length/2,0xcb);
    if(!rom.subarray(at-base,at-base+bytes.length).equals(Buffer.from(old,'hex')))
      throw Error('E068 still site mismatch at '+hex(at));
    bytes[0]=0xdc;
    bytes.writeInt32LE(entry+to-at,1);
    ops.push({block:0,offset:hex(at-base),expect:old,new:bytes.toString('hex'),note});
  }
  hook(0x6f56f9d7,'f1ecddb6dbc7fff050',0x200,'Branch before the BODY 2.6 vignette map');
  hook(0x6f56f75f,'811da500c946',0x280,'Bypass stock Soft Focus diffusion when OM4H is active');
  hook(0x6f56fa62,'891da500c964',0x300,'Bypass stock Grainy Film coarse grain when OM4H is active');
  return ops;
}
