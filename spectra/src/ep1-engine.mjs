// Local E068 patcher for Spectra and the offline release kit. Only a verified
// stock file or the exact pen-ep-mods BODY 2.6 build may supply original bytes.
const order = [1,3,0,2,6,4,7,5,11,10,9,8,13,14,12,15];
async function digest(bytes) {
  const hash = await crypto.subtle.digest('SHA-256',bytes);
  return Array.from(new Uint8Array(hash), b => b.toString(16).padStart(2,'0')).join('');
}

function applyStage(input, ops) {
  const out = new Uint8Array(input);
  const view = new DataView(out.buffer);
  let pos = 0;
  for (let block = 0; block < 4; block++) {
    const start = pos + 32;
    const length = view.getUint32(pos+12,true);
    const end = start + length;
    pos = end + 32;
    const edits = ops.filter(op => op[0] === block);
    if (!edits.length) continue;
    const data = new Uint8Array(length);
    for (let i=0;i<length;i+=16)
      for (let j=0;j<16;j++) data[i+j] = input[start+i+order[j]] ^ 255;
    for (const [,offset,edit] of edits) {
      // All copy sources in one edit refer to its pre-write state.
      const parts = (typeof edit === 'string' ? [{hex:edit}] : edit).map(part =>
        part.hex ? Uint8Array.from(part.hex.match(/../g), x => parseInt(x,16))
                 : data.slice(Number(part.copy), Number(part.copy)+part.length));
      let cursor = offset;
      for (const bytes of parts) {
        data.set(bytes,cursor);
        cursor += bytes.length;
      }
    }
    const plain = new DataView(data.buffer);
    let sum = 0;
    for (let i=start-32;i<start;i+=4) sum += view.getUint32(i,true);
    for (let i=end;i<end+28;i+=4) sum += view.getUint32(i,true);
    for (let i=0;i<length;i+=4) sum = (sum+plain.getUint32(i,true)) >>> 0;
    view.setUint32(end+28,-sum,true);
    for (let i=0;i<length;i+=16)
      for (let j=0;j<16;j++) out[start+i+order[j]] = data[i+j] ^ 255;
  }
  return out;
}

export async function applyEp1(input, patch) {
  if (patch.model !== 'E068' || input.length !== patch.size) throw Error('请选择 E-P1 原厂 1.4 或 BODY 2.6 的 BIN 文件。');
  if (!globalThis.crypto?.subtle) throw Error('请使用 HTTPS 或在本机浏览器打开离线安装工具。');
  const hash = await digest(input);
  if (hash === patch.stock) {
    input = applyStage(input,patch.upstream);
    if (await digest(input) !== patch.base) throw Error('BODY 2.6 中间校验失败。');
  } else if (hash !== patch.base) {
    throw Error('固件 SHA-256 不匹配。请使用 E-P1 原厂 1.4 或未修改的 pen-ep-mods BODY 2.6。');
  }
  const result = applyStage(input,patch.edits);
  if (await digest(result) !== patch.result) throw Error('E068 成品校验失败，已停止生成。');
  return result;
}
