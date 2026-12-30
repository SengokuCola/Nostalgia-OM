import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,rmSync,writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {buildEp1} from '../../../firmware/ep1.mjs';
import {applyOps} from '../../../firmware/ep1_patch.mjs';
import {bank,chineseMenuOps,filmIds} from '../../../firmware/src/ep1/menus.mjs';
import {loadCore,readBuiltFirmware,readFirmware,sha256} from './firmware.mjs';
import {activeLabel} from './language.mjs';
import {measureMenu,paintGlyph} from './lcd.mjs';
import {ui} from './ui.mjs';
import {tone} from './tone.mjs';
import {selectedExif} from './exif.mjs';
import {applicationProbe} from './boot.mjs';

const {EP1_V26:stock,OM3_EMU} = process.env;
const ids = [277,278,350,368,451,419,418,421,422,534,535,537,586,408,590,587,407,456,457,636,637,638];
const languages = ['zh-CN','zh-TW'];

function verifyGlyphs(before,after,language) {
  const a=bank(before,language), b=bank(after,language);
  const added=[];
  let count=0;
  for (const style of [1,a.font,a.font+1]) for (const size of [0,1]) {
    const map=a.pageMap(style,size);
    assert.equal(b.pageMap(style,size),map);
    for (let i=map;i<map+1024;i+=4) {
      if (!before.readUInt32LE(i)) {
        assert.equal(after.readUInt32LE(i),0);
        continue;
      }
      const page=a.ptr(i,2048), next=b.ptr(i,2048);
      for (let j=0;j<2048;j+=8) {
        const entry=page+j;
        if (!before.readUInt32LE(entry+4) && after.readUInt32LE(next+j+4)) {
          assert.equal(style,a.font);
          assert.equal(before.readBigUInt64LE(entry),0n);
          assert.equal(after.readUInt16LE(next+j+2),size?50:25);
          added.push(String.fromCharCode(64*(i-map)+j/8));
          continue;
        }
        assert.equal(before.readBigUInt64LE(entry),after.readBigUInt64LE(next+j));
        if (!before.readUInt32LE(entry+4)) continue;
        const w=before.readUInt16LE(entry), h=before.readUInt16LE(entry+2), pointer=a.ptr(entry+4,4);
        paintGlyph({w,h,pointer,x:0,y:0},k=>{
          assert.equal(after[k],before[k]);
          return before[k];
        },[],()=>{});
        count++;
      }
    }
  }
  const chars=language==='zh-CN'?'峰值斑马纹胶盒':'峰斑馬紋膠卷盒';
  assert.deepEqual(added.sort(),[...chars.repeat(2)].sort());
  return count;
}

test('localized resources preserve all original glyphs, bitmaps, icons and unrelated texts',{skip:!stock},()=>{
  const {blocks}=readFirmware(stock), orig=blocks[1];
  const ops=chineseMenuOps(orig,'EP1 LAB');
  assert.ok(ops.every(op=>op.block===1));
  const changed=applyOps(blocks,ops)[1];
  let end=0, count=0;
  for (const language of languages) {
    const a=bank(orig,language), b=bank(changed,language);
    assert.ok(orig.subarray(end,a.start).equals(changed.subarray(end,a.start)));
    end=a.end;
    for (let i=0;i<674;i++) {
      const offset=a.table+16*i;
      const same=(lo,hi)=>assert.ok(orig.subarray(lo,hi).equals(changed.subarray(lo,hi)),language+' '+i);
      same(offset+4,offset+16);
      if (!ids.includes(i)) {
        same(offset,offset+4);
        if (orig.readUInt32LE(offset)) assert.deepEqual(b.read(i),a.read(i));
      }
    }
    for (const i of [407,456,457,636,637,638]) assert.deepEqual(a.read(i)[0],b.read(i)[0]);
    for (const [icon,text] of [[456,409],[457,180]]) assert.equal(b.read(icon).at(-1).text,b.read(text)[0].text);
    count+=verifyGlyphs(orig,changed,language);
  }
  assert.equal(count,2712);
  assert.ok(orig.subarray(end).equals(changed.subarray(end)));
  assert.throws(()=>chineseMenuOps(orig,'A'.repeat(25)),/invalid text/);
  const broken=Buffer.from(orig);
  broken[bank(orig,'zh-CN').start+4]^=1;
  assert.throws(()=>chineseMenuOps(broken),/directory/);
});

test('a packed E068 build draws both sizes and selects films after reset in both Chinese languages',
  {skip:!stock||!OM3_EMU},async t=>{
    const dir=mkdtempSync(join(tmpdir(),'ep1-zh-'));
    t.after(()=>rmSync(dir,{recursive:true,force:true}));
    const patches=join(dir,'patches.json');
    const config=JSON.stringify({base:'2.6',chineseMenus:true,mode2Label:'EP1 LAB',ops:[]});
    writeFileSync(patches,config);
    const result=await buildEp1({stock,out:join(dir,'build'),version:'test',sourceHash:sha256(config),patches});
    assert.equal(result.build.chineseMenus,true);
    assert.deepEqual(result.build.changedBlocks,[0,1]);
    const fw=await readBuiltFirmware(result.image,result.proof);
    const {blocks}=fw, core=await loadCore();
    for (const language of languages) {
      const b=bank(blocks[1],language), tc=language==='zh-TW';
      const label=id=>b.read(id).map(r=>r.text).join('');
      assert.deepEqual([278,368,451,419,418,534,535,537,587].map(label),[
        tc?'膠卷盒':'胶卷盒','影像模式',tc?'峰值對焦 (MF)':'峰值对焦 (MF)',tc?'峰值強度':'峰值强度',tc?'斑馬紋':'斑马纹',
        'XPAN','21:9','5:4','EP1 LAB']);
      for (const large of [false,true]) {
        const commands=measureMenu({blocks,core,language,large},ids);
        assert.equal(commands.length,ids.length);
        for (const [i,cmd] of commands.entries()) {
          assert.equal(cmd.glyphs,label(ids[i]).length);
          assert.ok(cmd.w>0 && cmd.w<=(large?320:180),label(ids[i]));
        }
      }
      const camera=await applicationProbe({...fw,core,language,usb:'detached',batteryAdc:900,
        divResult:0,limit:40_500_000,keyInput:'late',fnAssignment:174,menuKeys:['left','left']});
      assert.equal(camera.language.loaded,true);
      assert.equal(camera.guiQueue.pictureMode?.open,true,camera.reason);
      assert.deepEqual(camera.guiQueue.pictureMode.writes.map(w=>w.value),[1,12]);
      assert.equal(activeLabel(core.mem,59),tc?'針孔相機效果':'针孔相机效果');
      const lut=Buffer.alloc(722);
      lut.write('LUT1');
      lut.writeUInt16LE(32,6);
      lut.write('SD FILM',706);
      const looks=[lut,null,null,null,null,null];
      const menu=await ui({blocks,core,language,looks,keys:['fn','right','ok']});
      assert.equal(menu.partial.status,'passed',menu.reason);
      assert.equal(menu.state.name,'柔焦效果');
      assert.ok(menu.overlay.peaking && menu.overlay.zebra);
      const preview=tone({blocks,core,language,looks,sd:menu.sd});
      assert.equal(preview.slots[0].origin,'SD');
      assert.deepEqual(preview.slots.map(s=>s.name),filmIds.map(label));
      const shot=selectedExif(core,menu.state,menu.artCode);
      assert.deepEqual([shot.jpeg,shot.orf],Array(2).fill('OLYMPUS DIGITAL CAMERA'));
    }
  });
