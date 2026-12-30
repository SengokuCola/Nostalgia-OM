import profile from './gold-daylight-profile.json';
import type { RawPreview } from './raw';
import { smoothstep } from './raw-highlights';

// The three LED densities were measured from a roll of Gold 200. The neutral
// print profile fixes gray and white viewing anchors. Its matrix is diagonal,
// so each film layer's density and its print response form a single 1-D curve.
const { negative, print } = profile;
const steps = 4096;
function makePrintCurve(channel: number) {
  return Float32Array.from({ length: steps + 1 }, (_, index) => {
    const t = (index / steps) ** 2;
    const density = t === 1 ? negative.dmax[channel] :
      negative.dmax[channel] * (1 - 1 / (1 + (t / (1 - t)) ** negative.gamma[channel]));
    const paper = print.dmax / (1 + Math.exp(print.matrix[channel][channel] * density + print.bias[channel]));
    const linear = 10 ** -paper;
    return linear <= .0031308 ? 12.92 * linear : 1.055 * linear ** (1 / 2.4) - .055;
  });
}
const curves = [0, 1, 2].map(makePrintCurve);

// All positive scene exposures fit on this grid, including values above display
// white. The square root gives extra samples to the steep toe near black.
function readPrint(channel: number, exposure: number) {
  const x = Math.max(0, exposure);
  const at = steps * Math.sqrt(x / (x + negative.half_exposure[channel]));
  const lo = Math.min(steps - 1, Math.floor(at));
  const curve = curves[channel];
  return curve[lo] + (at - lo) * (curve[lo + 1] - curve[lo]);
}

function layerMix(raw: RawPreview) {
  // As-shot WB, camera characterization, and layer mixing are linear. Compose
  // once so the final pass can work from sensor RGB without another full image.
  return negative.mix.map(row => [0, 1, 2].map(c => raw.asShot[c] * (
    row[0] * raw.matrix[0][c] + row[1] * raw.matrix[1][c] + row[2] * raw.matrix[2][c]
  )));
}

function layerValue(rgb: Float32Array, i: number, row: number[]) {
  return row[0] * rgb[i] + row[1] * rgb[i + 1] + row[2] * rgb[i + 2];
}

function median(values: Float64Array) {
  values.sort();
  return (values[values.length / 2 - 1] + values[values.length / 2]) * .5;
}

// Camera-to-film exposure offset was not recorded for the calibration roll.
// Anchor the trial to this frame's ordinary Gold midtones, up to one stop.
// No pixels from a matching reference photograph enter this calculation.
function printExposure(raw: RawPreview, base: Float32Array, mix: number[][], exposure: number) {
  const side = 32, count = side * side;
  const layers = new Float64Array(3 * count), luma = new Float64Array(count);
  for (let y = 0; y < side; y++) {
    const py = Math.floor((y + .5) * raw.height / side);
    for (let x = 0; x < side; x++) {
      const px = Math.floor((x + .5) * raw.width / side);
      const i = 3 * (py * raw.width + px), p = y * side + x;
      luma[p] = .2126 * base[i] + .7152 * base[i + 1] + .0722 * base[i + 2];
      for (let c = 0; c < 3; c++) layers[3 * p + c] = layerValue(raw.cameraRgb, i, mix[c]) * exposure;
    }
  }
  const target = median(luma);
  let low = -1, high = 1;
  for (let k = 0; k < 10; k++) {
    const ev = (low + high) / 2, gain = 2 ** ev;
    for (let p = 0; p < count; p++) {
      const i = 3 * p;
      luma[p] = .2126 * readPrint(0, layers[i] * gain) +
        .7152 * readPrint(1, layers[i + 1] * gain) + .0722 * readPrint(2, layers[i + 2] * gain);
    }
    if (median(luma) < target) low = ev;
    else high = ev;
  }
  return exposure * 2 ** ((low + high) / 2);
}

/** Combine an independent scene-linear negative/print rendering with the
 * ordinary Gold preview before spatial effects. Only the display buffer changes. */
export function applyGoldDaylight(img: Float32Array, raw: RawPreview, exposureEv: number) {
  const mix = layerMix(raw), gain = printExposure(raw, img, mix, 2 ** exposureEv);
  const loss = raw.highlightLoss;
  for (let i = 0, p = 0; i < img.length; i += 3, p++) {
    const weakest = Math.min(img[i], img[i + 1], img[i + 2]);
    const weight = .5 * (1 - smoothstep(.80, .97, weakest)) * (1 - (loss?.[p] ?? 0) / 255);
    if (weight === 0) continue;
    for (let c = 0; c < 3; c++) {
      const layer = gain * layerValue(raw.cameraRgb, i, mix[c]);
      const delta = readPrint(c, layer) - img[i + c];
      img[i + c] += weight * Math.max(-.12, Math.min(.12, delta));
    }
  }
}
