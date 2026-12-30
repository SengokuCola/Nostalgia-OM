/** Spectra portable film v1 (.sfi, originally .sfilm). The X1 reads only sectors 0..487. */
import { crc32 } from '../format';
import { parseLook, type Look } from '../pack';
import { A53_PACK_LEN, bakeA53StockPack } from './a53pack';
import { getDatasheetEngine } from './engine';
import { HW_ISP_BUNDLE_LEN, bakeHardwareIspBundle } from './hw_isp';
import { getStockSpec, isPhysicalActive, PHYSICAL_PAPERS, type PhysicalParams } from './types';

const text = new TextEncoder();
const decode = new TextDecoder('utf-8', { fatal: true });
const align = (n: number) => Math.ceil(n / 512) * 512;
const X1_SIZE = 249344;
const names = ['X1P7', 'APHF', 'OM4H', 'JSON'];
const fixed = [X1_SIZE, A53_PACK_LEN, HW_ISP_BUNDLE_LEN];
export const SFILM_LIMIT = 32;
export const MAX_SFILM_BYTES = 1024 * 1024;

function check(valid: unknown, msg: string): asserts valid {
  if (!valid) throw new Error('SFILM · ' + msg);
}
export function x1Compatible(look: Look): boolean {
  const p = look.physical;
  if (!p || !isPhysicalActive(look)) return false;
  const s = getStockSpec(p.stockId);
  return s.id === p.stockId && !!s.paperProfile && !!s.negProfile;
}
function sum(words: Uint8Array) {
  const v = new DataView(words.buffer, words.byteOffset, words.length);
  let h = 2166136261;
  for (let j = 0; j < words.length; j += 4) h = Math.imul(h ^ v.getUint32(j, true), 16777619);
  return h >>> 0;
}
function ascii(s: string, n: number): Uint8Array {
  return text.encode(s.replace(/[^ -~]/g, '').trim().slice(0, n - 1));
}
export function slotName(slot: number) {
  check(Number.isInteger(slot) && slot >= 1 && slot <= SFILM_LIMIT, '卷位应在 1 到 32 之间');
  return 'SF' + String(slot).padStart(4, '0') + '.sfi';
}
async function x1(p: PhysicalParams) {
  const library = (await import('./x1-p107.json')).default;
  const entry = library[p.stockId as keyof typeof library];
  check(entry?.data, '当前乳剂没有 X1 数据');
  const compressed = Uint8Array.from(atob(entry.data), c => c.charCodeAt(0));
  const stream = new Blob([compressed]).stream().pipeThrough(new DecompressionStream('gzip'));
  const data = new Uint8Array(await new Response(stream).arrayBuffer());
  check(data.length === X1_SIZE, 'X1 数据大小有误');
  const spec = getStockSpec(p.stockId, p.paperProfile);
  if (spec.paperProfile !== entry.paper) {
    // Project the selected medium directly to P107's 10-bit packed Y,V,U grid.
    const lut = getDatasheetEngine(spec.negProfile!, spec.paperProfile).getStage3PrintLutPublic();
    const v = new DataView(data.buffer);
    const q = (x: number) => Math.min(1020, Math.max(0, Math.round(x * 4)));
    for (let i = 0; i < lut.length; i += 3) {
      const r = lut[i] * 255, g = lut[i + 1] * 255, b = lut[i + 2] * 255;
      const y = q((19595 * r + 38470 * g + 7471 * b) / 65536);
      const cr = q(128 + (32768 * r - 27439 * g - 5329 * b) / 65536);
      const cb = q(128 + (-11059 * r - 21709 * g + 32768 * b) / 65536);
      v.setUint32(34316 + (i / 3) * 4, y | (cr << 10) | (cb << 20), true);
    }
  }
  if (!p.enableHalation) data.fill(0, 48, 60);
  if (!p.enableGrain) {
    data.fill(0, 239224 + 6176, 239224 + 6240);
    data.fill(0, 239224 + 7828, 239224 + 7832);
  }
  return { data, entry, spec };
}

export async function packSfilm(look: Look): Promise<Uint8Array> {
  check(x1Compatible(look), '请选择支持 X1 的彩色负片或电影负片');
  const recipe = parseLook(look);
  delete recipe.origin;
  delete recipe.lib;
  const p = recipe.physical!;
  const { data, entry, spec } = await x1(p);
  const json = text.encode(JSON.stringify({ schema: 'spectra.sfilm/1', look: recipe }));
  const chunks = [data, bakeA53StockPack(p), bakeHardwareIspBundle(p, 0), json];
  const total = chunks.reduce((n, b) => n + align(b.length), 512);
  check(total <= MAX_SFILM_BYTES, '配方过大');
  const bytes = new Uint8Array(total);
  const v = new DataView(bytes.buffer);
  const word = (i: number, x: number) => v.setUint32(i, x, true);
  bytes.set(text.encode('SFILM'));
  word(8, 1); word(12, total); word(16, 4); word(20, sum(data));
  bytes[24] = entry.id;
  bytes[25] = entry.art;
  bytes[26] = (!p.enableHalation ? 1 : 0) | (!p.enableGrain ? 2 : 0);
  bytes[27] = PHYSICAL_PAPERS.find(m => m.id === spec.paperProfile)!.code;
  word(28, spec.iso);
  bytes.set(ascii(recipe.name, 24).length ? ascii(recipe.name, 24) : ascii(spec.om3Name, 24), 32);
  bytes.set(ascii(entry.tag, 10), 56);
  bytes.set(ascii(spec.paperLabel, 32), 68);
  let off = 512;
  chunks.forEach((chunk, i) => {
    const at = 128 + i * 16;
    bytes.set(text.encode(names[i]), at);
    word(at + 4, off); word(at + 8, chunk.length); word(at + 12, crc32(chunk));
    bytes.set(chunk, off);
    off += align(chunk.length);
  });
  word(508, sum(bytes.subarray(0, 508)));
  return bytes;
}

export function unpackSfilm(bytes: Uint8Array): Look {
  check(bytes.length >= 512 && bytes.length <= MAX_SFILM_BYTES, '文件长度异常');
  const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const u = (i: number) => v.getUint32(i, true);
  check(decode.decode(bytes.subarray(0, 8)) === 'SFILM\0\0\0' && u(8) === 1 && u(16) === 4, '无法识别的版本');
  check(u(12) === bytes.length && sum(bytes.subarray(0, 508)) === u(508), '文件头损坏');
  let off = 512;
  const chunks = names.map((name, j) => {
    const at = 128 + j * 16, size = u(at + 8);
    check(decode.decode(bytes.subarray(at, at + 4)) === name && u(at + 4) === off &&
      size > 0 && off + size <= bytes.length && (j === 3 || size === fixed[j]), '数据布局有误');
    const chunk = bytes.subarray(off, off + size);
    check(crc32(chunk) === u(at + 12), name + ' 数据校验失败');
    check(!bytes.subarray(off + size, off + align(size)).some(Boolean), '分区填充损坏');
    off += align(size);
    return chunk;
  });
  check(off === bytes.length && sum(chunks[0]) === u(20), 'X1 参数校验失败');
  const doc = JSON.parse(decode.decode(chunks[3]));
  check(doc?.schema === 'spectra.sfilm/1' && doc.look?.physical, '缺少胶卷配方');
  const look = parseLook(doc.look);
  delete look.origin;
  delete look.lib;
  check(x1Compatible(look) && !!look.name.trim(), '当前版本不支持该胶卷');
  const p = look.physical!;
  const spec = getStockSpec(p.stockId, p.paperProfile);
  check((!doc.look.physical.paperProfile || doc.look.physical.paperProfile === spec.paperProfile) &&
    PHYSICAL_PAPERS.find(m => m.id === spec.paperProfile)?.code === bytes[27], '印相材料不匹配');
  return look;
}

export function sfiArchive(files: {name: string; data: Uint8Array}[]) {
  return files.map(({name,data}) => {
    check(/^SF\d{4}\.sfi$/.test(name) && slotName(Number(name.slice(2,6))) === name, '胶卷文件名无效');
    return {name: 'FILM/' + name, data};
  });
}

/** A single export and a batch use the same 8.3 names, with no sidecar. */
export async function sfiFiles(entries: {slot: number; look: Look}[], progress?: (n: number) => void) {
  check(entries.length <= SFILM_LIMIT && entries.every(e => x1Compatible(e.look)), '最多可选 32 卷兼容胶片');
  const names = entries.map(e => slotName(e.slot));
  check(new Set(names).size === names.length, '存在重复卷位');
  const files: { name: string; data: Uint8Array }[] = [];
  for (const [i, e] of entries.entries()) {
    progress?.(i + 1);
    files.push({ name: names[i], data: await packSfilm(e.look) });
  }
  return files;
}
