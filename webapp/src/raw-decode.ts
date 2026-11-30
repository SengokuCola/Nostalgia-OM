import { LibRaw } from '@colorhythm/libraw-wasm';
import { omProcessing, type RawPreview } from './raw';
import { recoverRawHighlights } from './raw-highlights';

// Integrate each output footprint in the source lattice. Red and blue can sit
// half a sensor pixel away from a 2×2 cell's centre; green's two sites average
// to the centre. Preserve those offsets when the preview is scaled.
function footprintWeights(input: number, output: number, phase: number) {
  const step = input / output;
  return Array.from({ length: output }, (_, i) => {
    const lo = i * step + phase, hi = (i + 1) * step + phase;
    const start = Math.max(0, Math.floor(lo)), end = Math.min(input, Math.ceil(hi));
    const weights = Array.from({ length: end - start }, (_, j) => {
      const k = start + j;
      const left = k === 0 ? lo : Math.max(lo, k);
      const right = k === input - 1 ? hi : Math.min(hi, k + 1);
      return (right - left) / step;
    });
    return { start, weights };
  });
}

/** One RGB sample per 2×2 CFA cell, box averaged to the preview size. Export at
 * sensor resolution uses the offline developer's full-resolution demosaic. */
export function decodeOrf(decoder: LibRaw, bytes: ArrayBuffer, maxSide: number, processing = omProcessing(bytes)): RawPreview {
  decoder.open(bytes);
  decoder.unpack();
  const plane = decoder.getRawImage();
  if (!plane || !decoder.getFilters() || decoder.getColors() !== 3) throw new Error('此 ORF 的感光阵列格式暂不支持');
  const nativeW = decoder.getRawWidth(), nativeH = decoder.getRawHeight();
  const left = decoder.getLeftMargin(), top = decoder.getTopMargin();
  const activeW = decoder.getActiveWidth(), activeH = decoder.getActiveHeight();
  const [x, y, w, h] = processing.crop ?? [left, top, activeW, activeH];
  if (x < left || y < top || x + w > Math.min(nativeW, left + activeW) ||
      y + h > Math.min(nativeH, top + activeH) || plane.length < nativeW * nativeH || w < 2 || h < 2) {
    throw new Error('ORF 有效画幅无效');
  }
  const cellsW = Math.floor(w / 2), cellsH = Math.floor(h / 2);
  const scale = Math.min(1, maxSide / Math.max(cellsW, cellsH));
  const rw = Math.max(1, Math.round(cellsW * scale)), rh = Math.max(1, Math.round(cellsH * scale));
  const channels = [0, 1, 2, 3].map(i => {
    const c = decoder.color(y - top + (i >> 1), x - left + i % 2);
    const key = 'RGB'.indexOf(String.fromCharCode(decoder.getCdesc(c)));
    const black = decoder.getBlackLevel(c);
    const white = decoder.getLinearMax(c) || decoder.getColorMaximum();
    if (key < 0 || white <= black) throw new Error('ORF 通道或黑白电平无效');
    return { key, black, gain: 1 / (white - black), offset: (i >> 1) * nativeW + i % 2 };
  });
  // LibRaw can expose mosaics with a larger repeat than a Bayer cell.
  // Check the colour layout over its CFA lookup tile before sampling as 2×2.
  const greens = channels.map(c => c.key === 1);
  if (channels.map(c => c.key).sort().join('') !== '0112' || greens[0] !== greens[3])
    throw new Error('此 ORF 的感光阵列不是标准 Bayer 排列');
  for (let row = 0; row < Math.min(h, 16); row++) {
    for (let col = 0; col < Math.min(w, 16); col++) {
      const channel = decoder.color(y - top + row, x - left + col);
      if (decoder.getCdesc(channel) !== 'RGB'.charCodeAt(channels[2 * (row % 2) + col % 2].key))
        throw new Error('此 ORF 的感光阵列不是重复的 2×2 Bayer 排列');
    }
  }
  const asShot = [0, 1, 2].map(c => decoder.getCamMul(c) / decoder.getCamMul(1)) as RawPreview['asShot'];
  if (asShot.some(v => !Number.isFinite(v) || v <= 0)) throw new Error('ORF 缺少有效的拍摄白平衡');
  const matrix = [0, 1, 2].map(r => [0, 1, 2].map(c => decoder.getCmatrix(r, c)));
  for (const row of matrix) {
    const sum = row.reduce((a, b) => a + b, 0);
    if (!Number.isFinite(sum) || sum <= 0) throw new Error('ORF 缺少有效的机身色彩矩阵');
    for (let c = 0; c < 3; c++) row[c] /= sum;
  }
  const flip = decoder.getFlip(), transposed = Boolean(flip & 4);
  const width = transposed ? rh : rw, height = transposed ? rw : rh;
  // Recover at sensor-cell resolution. Averaging a clipped sky sample with an
  // adjacent leaf first would turn a lost channel into an apparently valid one.
  const cells = new Float32Array(cellsW * cellsH * 3);
  const greenPeak = new Float32Array(cellsW * cellsH);
  for (let by = 0; by < cellsH; by++) {
    let p = (y + by * 2) * nativeW + x;
    for (let bx = 0; bx < cellsW; bx++, p += 2) {
      const pixel = by * cellsW + bx, q = pixel * 3;
      for (const c of channels) {
        const v = (plane[p + c.offset] - c.black) * c.gain;
        if (c.key === 1) {
          cells[q + 1] += v * .5;
          greenPeak[pixel] = Math.max(greenPeak[pixel], v);
        } else cells[q + c.key] = v;
      }
    }
  }
  const cellLoss = new Uint8Array(cellsW * cellsH);
  recoverRawHighlights(cells, cellsW, cellsH, asShot, greenPeak, cellLoss);
  const cameraRgb = new Float32Array(width * height * 3);
  const highlightLoss = new Uint8Array(width * height);
  // The fourth resampled field is a scalar confidence at the centre of the
  // Bayer cell. Give it the same footprint and orientation as the green plane.
  for (let c = 0; c < 4; c++) {
    const confidence = c === 3;
    const field = confidence ? cellLoss : cells;
    const stride = confidence ? 1 : 3;
    const channel = confidence ? 0 : c;
    const centred = confidence || c === 1;
    const site = channels.findIndex(s => s.key === c);
    const columns = footprintWeights(cellsW, rw, centred ? 0 : .25 - .5 * (site % 2));
    const rows = footprintWeights(cellsH, rh, centred ? 0 : .25 - .5 * (site >> 1));
    for (let j = 0; j < rh; j++) {
      const dy = flip & 2 ? rh - j - 1 : j;
      const row = rows[j];
      for (let i = 0; i < rw; i++) {
        const dx = flip & 1 ? rw - i - 1 : i;
        const col = columns[i];
        let value = 0;
        for (let by = 0; by < row.weights.length; by++) {
          const at = stride * ((row.start + by) * cellsW + col.start) + channel;
          let horizontal = 0;
          for (let bx = 0; bx < col.weights.length; bx++) horizontal += field[at + stride * bx] * col.weights[bx];
          value += horizontal * row.weights[by];
        }
        const p = transposed ? dx * width + dy : dy * width + dx;
        if (confidence) highlightLoss[p] = Math.round(value);
        else cameraRgb[3 * p + c] = value;
      }
    }
  }
  const capture = decoder.getImgOther();
  return { width, height, cameraRgb, highlightLoss, matrix, asShot, presets: processing.presets,
    iso: capture.iso_speed, aperture: capture.aperture, shutter: capture.shutter };
}
