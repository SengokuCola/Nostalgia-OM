export function smoothstep(low: number, high: number, x: number) {
  const t = Math.min(1, Math.max(0, (x - low) / (high - low)));
  return t * t * (3 - 2 * t);
}

/** When only one sensor channel is lost, borrow colour ratios from nearby
 * unsaturated cells. As two channels become unreliable, fade their estimates
 * towards the capture illuminant. Film WB is applied later, to the same scene. */
export function recoverRawHighlights(rgb: Float32Array, width: number, height: number,
    asShot: readonly number[], greenPeak?: Float32Array, loss?: Uint8Array) {
  const nearWhite = [[], [], []] as number[][];
  const clipLevel = (p: number, c: number) => c === 1 && greenPeak ? greenPeak[p / 3] : rgb[p + c];
  const greenLow = (p: number) => 2 * rgb[p + 1] - clipLevel(p, 1);
  const secondColour = (p: number) => {
    const r = rgb[p], g = greenLow(p), b = rgb[p + 2];
    return Math.max(Math.min(r, g), Math.min(r, b), Math.min(g, b));
  };
  const ambiguity = (p: number) => smoothstep(.92, .992, secondColour(p));
  const clipWeight = (p: number, c: number) => {
    const high = smoothstep(.985, .998, clipLevel(p, c));
    return c === 1 ? .5 * (high + smoothstep(.985, .998, greenLow(p))) : high;
  };
  let anyClipped = false;
  for (let p = 0; p < rgb.length; p += 3) {
    if (Math.max(rgb[p], clipLevel(p, 1), rgb[p + 2]) <= .985) continue;
    anyClipped = true;
    const second = secondColour(p);
    if (loss) loss[p / 3] = Math.round(255 * smoothstep(.985, .998, second));
    if (smoothstep(.92, .992, second) < 1)
      for (let c = 0; c < 3; c++) if (clipLevel(p, c) > .985) nearWhite[c].push(p);
  }
  if (!anyClipped) return;
  // Leave the original values available as guides for other channels.
  const extra = nearWhite.map(pixels => new Float32Array(pixels.length));
  const gw = Math.ceil(width / 8), gh = Math.ceil(height / 8), stride = gw + 1;
  for (let c = 0; c < 3; c++) {
    const pixels = nearWhite[c];
    if (!pixels.length) continue;
    const weights = new Float32Array(pixels.length);
    for (let ref = 0; ref < 3; ref++) {
      if (ref === c) continue;
      const sums = Array.from({ length: 3 }, () => new Float64Array(stride * (gh + 1)));
      const [count, target, guide] = sums;
      for (let y = 0; y < height; y++) {
        const row = (1 + (y >> 3)) * stride + 1;
        for (let x = 0, p = 3 * width * y; x < width; x++, p += 3) {
          const a = rgb[p + c], b = rgb[p + ref];
          if (a < .5 || clipLevel(p, c) > .965 || b < .08 || clipLevel(p, ref) > .965) continue;
          const bin = row + (x >> 3);
          count[bin]++; target[bin] += a; guide[bin] += b;
        }
      }
      // Integral images on the small grid keep all window sizes constant cost.
      for (const sum of sums) {
        for (let y = 1; y <= gh; y++) for (let x = 1; x <= gw; x++) {
          const i = y * stride + x;
          sum[i] += sum[i - 1] + sum[i - stride] - sum[i - 1 - stride];
        }
      }
      const ratios = new Float32Array(gw * gh);
      for (let y = 0; y < gh; y++) for (let x = 0; x < gw; x++) {
        for (const radius of [0, 1, 2, 4, 8]) {
          const l = Math.max(0, x - radius), r = Math.min(gw, x + radius + 1);
          const t = Math.max(0, y - radius) * stride, b = Math.min(gh, y + radius + 1) * stride;
          const area = (s: Float64Array) => s[b + r] - s[t + r] - s[b + l] + s[t + l];
          if (area(count) < 8) continue;
          ratios[y * gw + x] = area(target) / area(guide);
          break;
        }
      }
      pixels.forEach((p, i) => {
        const x = Math.max(0, Math.min(gw-1, ((p / 3) % width - 3.5) / 8));
        const y = Math.max(0, Math.min(gh-1, (Math.floor(p / 3 / width) - 3.5) / 8));
        const x0 = Math.floor(x), y0 = Math.floor(y), dx = x-x0, dy = y-y0;
        const x1 = Math.min(gw-1, x0+1), y1 = Math.min(gh-1, y0+1);
        const values = [ratios[y0*gw+x0], ratios[y0*gw+x1], ratios[y1*gw+x0], ratios[y1*gw+x1]];
        const w = [(1-dy)*(1-dx), (1-dy)*dx, dy*(1-dx), dy*dx];
        const b = rgb[p + ref], weight = b * smoothstep(.02, .08, b) * (1 - smoothstep(.965, .998, clipLevel(p, ref)));
        for (let k = 0; k < 4; k++) if (values[k] > 0) {
          extra[c][i] += weight * w[k] * values[k] * b;
          weights[i] += weight * w[k];
        }
      });
    }
    pixels.forEach((p, i) => {
      const measured = rgb[p + c];
      extra[c][i] = weights[i] > 0 ? Math.max(0, Math.min(4, extra[c][i] / weights[i]) - measured)
        * clipWeight(p, c) * (1 - ambiguity(p)) : 0;
    });
  }
  for (let p = 0; p < rgb.length; p += 3) {
    if (Math.max(rgb[p], clipLevel(p, 1), rgb[p + 2]) <= .985) continue;
    const fade = ambiguity(p);
    if (!fade) continue;
    const white = Math.max(rgb[p] * asShot[0], rgb[p + 1] * asShot[1], rgb[p + 2] * asShot[2]);
    for (let c = 0; c < 3; c++)
      rgb[p + c] += fade * clipWeight(p, c) * Math.max(0, white / asShot[c] - rgb[p + c]);
  }
  nearWhite.forEach((pixels, c) => pixels.forEach((p, i) => { rgb[p + c] += extra[c][i]; }));
}
