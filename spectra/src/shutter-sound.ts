// Custom OM-3 Electronic Shutter Sound Editor (48 kHz, 16-bit PCM Stereo RIFF/WAVE, 128-byte native header)
// Writes OM3MOD/SHUTTER1.WAV .. SHUTTER3.WAV (max 176 KiB / ~0.90 s per slot).

export const SHUTTER_SR = 48000;
export const SHUTTER_MAX_BYTES = 180224; // 176 KiB (matches SB_WAV_MAX in shutter_beep.inc, 0xa4000000 buffer)
export const SHUTTER_MAX_SAMPLES = Math.floor((SHUTTER_MAX_BYTES - 128) / 4); // 45,024 (~0.93 s stereo)
export const SHUTTER_MAX_MS = 900;

export type PresetId = 'slr' | 'rangefinder' | 'crisp' | 'wind';

export interface ShutterPreset {
  id: PresetId;
  name: string;
  desc: string;
}

export const SHUTTER_PRESETS: ShutterPreset[] = [
  { id: 'slr', name: '经典单反', desc: '清脆反光板 + 金属帘幕声 (~140ms)' },
  { id: 'rangefinder', name: '旁轴布帘', desc: '轻柔顺滑的布帘快门 (~95ms)' },
  { id: 'crisp', name: '清脆双帘', desc: '干净利落的机械双帘声 (~110ms)' },
  { id: 'wind', name: '快门+过片', desc: '快门释放后带机械过片声 (~380ms)' },
];

/** Deterministic PRNG for reproducible procedural shutter presets. */
function mulberry32(seed: number): () => number {
  let a = seed >>> 0;
  return () => {
    a |= 0;
    a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

/** Synthesize a realistic mechanical shutter click at 48 kHz mono. */
export function synthesizePreset(id: PresetId): Float32Array {
  const sr = SHUTTER_SR;
  const rand = mulberry32(id === 'slr' ? 101 : id === 'rangefinder' ? 202 : id === 'crisp' ? 303 : 404);
  const durMs = id === 'slr' ? 140 : id === 'rangefinder' ? 95 : id === 'crisp' ? 110 : 380;
  const n = Math.floor((sr * durMs) / 1000);
  const out = new Float32Array(n);

  const addClick = (
    startMs: number,
    decayMs: number,
    amp: number,
    fLow: number,
    fHigh: number,
    noiseMix: number,
  ) => {
    const s0 = Math.floor((sr * startMs) / 1000);
    const tau = (sr * decayMs) / 1000;
    const len = Math.min(n - s0, Math.floor(tau * 6));
    let lp = 0;
    for (let i = 0; i < len; i++) {
      if (s0 + i < 0 || s0 + i >= n) continue;
      const t = i / sr;
      const env = Math.exp(-i / tau);
      const attack = Math.min(1, i / (sr * 0.0008));
      const wn = rand() * 2 - 1;
      lp = lp * 0.65 + wn * 0.35;
      const tone =
        0.55 * Math.sin(2 * Math.PI * fLow * t) +
        0.45 * Math.sin(2 * Math.PI * fHigh * t);
      out[s0 + i] += amp * attack * env * (tone * (1 - noiseMix) + lp * noiseMix);
    }
  };

  if (id === 'slr') {
    // Mirror slap + first curtain + second curtain + mirror return
    addClick(0, 7, 0.95, 220, 1450, 0.55);
    addClick(14, 9, 0.72, 340, 2600, 0.65);
    addClick(42, 16, 0.88, 175, 1180, 0.50);
    addClick(68, 12, 0.40, 480, 3100, 0.70);
  } else if (id === 'rangefinder') {
    // Soft damped cloth focal-plane shutter
    addClick(0, 5, 0.55, 260, 1650, 0.72);
    addClick(16, 11, 0.70, 190, 920, 0.65);
    addClick(34, 8, 0.32, 310, 1400, 0.75);
  } else if (id === 'crisp') {
    // Tight dual-curtain snap
    addClick(0, 4, 0.90, 420, 3200, 0.60);
    addClick(24, 7, 0.95, 310, 2400, 0.55);
    addClick(40, 6, 0.35, 580, 3800, 0.68);
  } else {
    // Shutter click + manual film advance ratchet ticks
    addClick(0, 6, 0.90, 240, 1600, 0.55);
    addClick(28, 12, 0.80, 185, 1250, 0.52);
    for (let k = 0; k < 7; k++) {
      addClick(125 + k * 31, 4.5, 0.24 + (k % 2) * 0.06, 950 + k * 45, 3400, 0.78);
    }
  }

  return normalizeSamples(out, 0.9);
}

/** Peak-normalize audio samples to target peak (default 0.9 ~= -0.9 dBFS). */
export function normalizeSamples(samples: Float32Array, targetPeak = 0.9): Float32Array {
  let peak = 0;
  for (let i = 0; i < samples.length; i++) {
    const a = Math.abs(samples[i]);
    if (a > peak) peak = a;
  }
  const out = new Float32Array(samples.length);
  if (peak < 1e-6) return out;
  const gain = targetPeak / peak;
  for (let i = 0; i < samples.length; i++) {
    out[i] = Math.max(-1, Math.min(1, samples[i] * gain));
  }
  return out;
}

/** Encode 48 kHz mono Float32 samples into OM-3's native 48 kHz 16-bit dual-mono stereo
 *  RIFF/WAVE with 128-byte header (fmt + 2 LIST chunks + data @128), padded with 32 ms
 *  trailing silence and aligned to a 1536-byte (384 stereo frames) DMA block boundary. */
export function encodeWav48kMono(samples: Float32Array): Uint8Array {
  const trailSamples = Math.round(SHUTTER_SR * 0.032); // 32 ms silence tail
  const rawCount = Math.min(samples.length, SHUTTER_MAX_SAMPLES - trailSamples - 384);
  const paddedSamples = Math.ceil((rawCount + trailSamples) / 384) * 384; // 384 stereo frames = 1536 bytes
  const count = Math.min(paddedSamples, Math.floor((SHUTTER_MAX_BYTES - 128) / 1536) * 384);
  const dataBytes = count * 4;
  const totalBytes = 128 + dataBytes;
  const buf = new ArrayBuffer(totalBytes);
  const view = new DataView(buf);
  const writeStr = (off: number, s: string) => {
    for (let i = 0; i < s.length; i++) view.setUint8(off + i, s.charCodeAt(i));
  };
  writeStr(0, 'RIFF');
  view.setUint32(4, totalBytes - 8, true);
  writeStr(8, 'WAVE');
  writeStr(12, 'fmt ');
  view.setUint32(16, 16, true); // PCM fmt chunk size
  view.setUint16(20, 1, true); // PCM format tag
  view.setUint16(22, 2, true); // Stereo (2 channels, required by OM-3 audio DSP)
  view.setUint32(24, SHUTTER_SR, true); // 48000 Hz
  view.setUint32(28, SHUTTER_SR * 4, true); // Byte rate (192000 B/s)
  view.setUint16(32, 4, true); // Block align (4 bytes/frame)
  view.setUint16(34, 16, true); // 16-bit
  // Native OM-3 LIST/INFO chunks so `data` starts at byte offset 128
  writeStr(36, 'LIST');
  view.setUint32(40, 44, true);
  writeStr(44, 'INFOIKEY');
  view.setUint32(52, 32, true);
  writeStr(56, 'PRM_AUD_SHUT1_VOL');
  writeStr(88, 'LIST');
  view.setUint32(92, 24, true);
  writeStr(120, 'data');
  view.setUint32(124, dataBytes, true);

  let off = 128;
  for (let i = 0; i < rawCount; i++) {
    // Clean headroom (-2 dBFS) for OM-3's full-gain PRM_AUD_SHUT1_VOL hardware amp
    const s = Math.max(-1, Math.min(1, samples[i] * 0.80));
    const v = s < 0 ? Math.round(s * 32768) : Math.round(s * 32767);
    view.setInt16(off, v, true);
    view.setInt16(off + 2, v, true);
    off += 4;
  }
  return new Uint8Array(buf);
}

/** Decode any browser-supported audio file and resample to 48 kHz mono Float32Array. */
async function decodeAudioFileTo48kMono(file: File): Promise<Float32Array> {
  const arr = await file.arrayBuffer();
  const Ctx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
  const ctx = new Ctx();
  try {
    const decoded = await ctx.decodeAudioData(arr.slice(0));
    const targetLen = Math.max(1, Math.round(decoded.duration * SHUTTER_SR));
    const offline = new OfflineAudioContext(1, targetLen, SHUTTER_SR);
    const src = offline.createBufferSource();
    src.buffer = decoded;
    src.connect(offline.destination);
    src.start(0);
    const rendered = await offline.startRendering();
    return new Float32Array(rendered.getChannelData(0));
  } finally {
    await ctx.close().catch(() => {});
  }
}

/** Open the OM-3 Custom Shutter Sound Editor modal dialog. */
export function openShutterSoundModal(): void {
  const dlg = document.createElement('dialog');
  dlg.className = 'modal';
  dlg.style.maxWidth = '560px';
  dlg.style.width = 'min(94vw, 560px)';

  let slot = 1;
  let fullSamples: Float32Array = synthesizePreset('slr');
  let sourceName = '内置预设：经典单反';
  let trimStartMs = 0;
  let trimEndMs = Math.round((fullSamples.length / SHUTTER_SR) * 1000);
  let doNormalize = true;
  let playCtx: AudioContext | null = null;

  const totalMs = () => Math.max(1, Math.round((fullSamples.length / SHUTTER_SR) * 1000));

  const getTrimmedSamples = (): Float32Array => {
    const s0 = Math.max(0, Math.min(fullSamples.length - 1, Math.round((trimStartMs / 1000) * SHUTTER_SR)));
    const maxEnd = Math.min(fullSamples.length, s0 + SHUTTER_MAX_SAMPLES);
    const s1 = Math.max(s0 + 1, Math.min(maxEnd, Math.round((trimEndMs / 1000) * SHUTTER_SR)));
    const slice = fullSamples.subarray(s0, s1);
    return doNormalize ? normalizeSamples(slice, 0.9) : new Float32Array(slice);
  };

  dlg.innerHTML = `
    <form method="dialog" class="modal-head">
      <h2>OM-3 自定义电子快门音效</h2>
      <button class="icon" aria-label="关闭">×</button>
    </form>
    <div class="modal-body" style="display:flex;flex-direction:column;gap:12px;">
      <p style="margin:0;font-size:12px;opacity:.82;line-height:1.5;">
        生成 48 kHz 16-bit PCM 标准 WAV（最长 1.8 秒 / 176 KiB），放入 SD 卡 <code>OM3MOD/SHUTTER1..3.WAV</code>。
        刷入固件后在相机 <b>拍摄菜单 1 → 7. 驱动模式 → 电子快门音 / 快门音量</b> 开启即可使用。
      </p>

      <div style="display:flex;gap:8px;align-items:center;flex-wrap:wrap;">
        <label style="font-size:12px;opacity:.85;">目标槽位：</label>
        <select id="ss-slot" style="padding:4px 8px;">
          <option value="1">音效 1（SHUTTER1.WAV）</option>
          <option value="2">音效 2（SHUTTER2.WAV）</option>
          <option value="3">音效 3（SHUTTER3.WAV）</option>
        </select>
        <label class="button" style="cursor:pointer;padding:4px 10px;border:1px solid currentColor;border-radius:4px;font-size:12px;">
          导入音频 (WAV/MP3/FLAC/M4A/OGG)
          <input id="ss-file" type="file" accept="audio/*" style="display:none;">
        </label>
      </div>

      <div style="display:flex;gap:6px;flex-wrap:wrap;align-items:center;">
        <span style="font-size:12px;opacity:.8;">内置机械快门预设：</span>
        ${SHUTTER_PRESETS.map(
          (p) => `<button type="button" data-preset="${p.id}" title="${p.desc}" style="font-size:12px;padding:3px 8px;">${p.name}</button>`,
        ).join('')}
      </div>

      <div style="position:relative;background:#111;border:1px solid rgba(255,255,255,.15);border-radius:6px;padding:6px;">
        <canvas id="ss-wave" width="500" height="104" style="width:100%;height:104px;display:block;"></canvas>
        <div id="ss-meta" style="font-size:11px;opacity:.78;margin-top:4px;display:flex;justify-content:space-between;"></div>
      </div>

      <div style="display:grid;grid-template-columns:1fr 1fr;gap:10px;font-size:12px;">
        <label style="display:flex;flex-direction:column;gap:4px;">
          <span>起点：<b id="ss-start-lbl">0 ms</b></span>
          <input id="ss-start" type="range" min="0" max="140" value="0" step="1">
        </label>
        <label style="display:flex;flex-direction:column;gap:4px;">
          <span>终点：<b id="ss-end-lbl">140 ms</b></span>
          <input id="ss-end" type="range" min="1" max="140" value="140" step="1">
        </label>
      </div>

      <div style="display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:8px;font-size:12px;">
        <label style="display:flex;align-items:center;gap:6px;cursor:pointer;">
          <input id="ss-norm" type="checkbox" checked> 自动音量标准化（防止过小或削波）
        </label>
        <div style="display:flex;gap:6px;flex-wrap:wrap;">
          <button type="button" id="ss-play-1">▶ 单张试听</button>
          <button type="button" data-fps="10">10 fps</button>
          <button type="button" data-fps="20">20 fps</button>
          <button type="button" data-fps="25">25 fps</button>
          <button type="button" data-fps="50">50 fps</button>
        </div>
      </div>

      <div id="ss-status" style="font-size:12px;min-height:18px;opacity:.9;"></div>
    </div>
    <div class="modal-actions">
      <button type="button" id="ss-download">下载 SHUTTER1.WAV</button>
      <button type="button" id="ss-write-sd" class="primary">写入 SD 卡 OM3MOD/</button>
    </div>
  `;

  document.body.appendChild(dlg);
  dlg.showModal();

  const $ = <T extends HTMLElement>(sel: string) => dlg.querySelector(sel) as T;
  const slotSel = $<HTMLSelectElement>('#ss-slot');
  const fileInp = $<HTMLInputElement>('#ss-file');
  const canvas = $<HTMLCanvasElement>('#ss-wave');
  const metaEl = $<HTMLDivElement>('#ss-meta');
  const startInp = $<HTMLInputElement>('#ss-start');
  const endInp = $<HTMLInputElement>('#ss-end');
  const startLbl = $<HTMLElement>('#ss-start-lbl');
  const endLbl = $<HTMLElement>('#ss-end-lbl');
  const normChk = $<HTMLInputElement>('#ss-norm');
  const statusEl = $<HTMLDivElement>('#ss-status');
  const dlBtn = $<HTMLButtonElement>('#ss-download');
  const sdBtn = $<HTMLButtonElement>('#ss-write-sd');

  const setStatus = (msg: string, isErr = false) => {
    statusEl.textContent = msg;
    statusEl.style.color = isErr ? '#ff7b72' : '#7ee787';
  };

  const drawWaveform = () => {
    const ctx = canvas.getContext('2d');
    if (!ctx) return;
    const W = canvas.width;
    const H = canvas.height;
    ctx.clearRect(0, 0, W, H);
    ctx.fillStyle = '#141414';
    ctx.fillRect(0, 0, W, H);

    const tMax = totalMs();
    const x0 = Math.round((trimStartMs / tMax) * W);
    const x1 = Math.round((trimEndMs / tMax) * W);

    // Highlight selected trim region
    ctx.fillStyle = 'rgba(240, 138, 60, 0.18)';
    ctx.fillRect(x0, 0, Math.max(1, x1 - x0), H);

    // Center baseline
    ctx.strokeStyle = 'rgba(255,255,255,0.12)';
    ctx.beginPath();
    ctx.moveTo(0, H / 2);
    ctx.lineTo(W, H / 2);
    ctx.stroke();

    // Waveform bars
    const step = Math.max(1, Math.floor(fullSamples.length / W));
    for (let x = 0; x < W; x++) {
      const i0 = x * step;
      let mn = 0;
      let mx = 0;
      for (let k = 0; k < step && i0 + k < fullSamples.length; k++) {
        const v = fullSamples[i0 + k];
        if (v < mn) mn = v;
        if (v > mx) mx = v;
      }
      const inSel = x >= x0 && x <= x1;
      ctx.fillStyle = inSel ? '#f08a3c' : 'rgba(255,255,255,0.28)';
      const yTop = Math.round(((1 - mx) * H) / 2);
      const yBot = Math.round(((1 - mn) * H) / 2);
      ctx.fillRect(x, yTop, 1, Math.max(1, yBot - yTop));
    }

    // Trim handles
    ctx.fillStyle = '#ffb870';
    ctx.fillRect(x0, 0, 2, H);
    ctx.fillRect(Math.max(0, x1 - 2), 0, 2, H);

    const trimmed = getTrimmedSamples();
    const dur = Math.round((trimmed.length / SHUTTER_SR) * 1000);
    const kb = ((44 + trimmed.length * 2) / 1024).toFixed(1);
    metaEl.innerHTML = `<span>${sourceName}</span><span>裁剪后 ${dur} ms · ${kb} KiB (48kHz 16-bit Mono)</span>`;
    startLbl.textContent = `${trimStartMs} ms`;
    endLbl.textContent = `${trimEndMs} ms`;
    dlBtn.textContent = `下载 SHUTTER${slot}.WAV`;
  };

  const resetSliders = () => {
    const tMax = totalMs();
    trimStartMs = 0;
    trimEndMs = Math.min(tMax, SHUTTER_MAX_MS);
    startInp.max = String(Math.max(0, tMax - 1));
    endInp.max = String(tMax);
    startInp.value = String(trimStartMs);
    endInp.value = String(trimEndMs);
    drawWaveform();
  };

  const playSamples = (fps = 0) => {
    const trimmed = getTrimmedSamples();
    const Ctx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
    if (!playCtx || playCtx.state === 'closed') playCtx = new Ctx();
    const buf = playCtx.createBuffer(1, trimmed.length, SHUTTER_SR);
    buf.getChannelData(0).set(trimmed);
    const now = playCtx.currentTime;
    const shots = fps > 0 ? 6 : 1;
    const interval = fps > 0 ? 1 / fps : 0;
    for (let i = 0; i < shots; i++) {
      const src = playCtx.createBufferSource();
      src.buffer = buf;
      src.connect(playCtx.destination);
      src.start(now + i * interval);
    }
  };

  slotSel.addEventListener('change', () => {
    slot = Number(slotSel.value) || 1;
    drawWaveform();
  });

  startInp.addEventListener('input', () => {
    trimStartMs = Number(startInp.value);
    if (trimEndMs <= trimStartMs) {
      trimEndMs = Math.min(totalMs(), trimStartMs + 10);
      endInp.value = String(trimEndMs);
    }
    if (trimEndMs - trimStartMs > SHUTTER_MAX_MS) {
      trimEndMs = trimStartMs + SHUTTER_MAX_MS;
      endInp.value = String(trimEndMs);
    }
    drawWaveform();
  });

  endInp.addEventListener('input', () => {
    trimEndMs = Number(endInp.value);
    if (trimEndMs <= trimStartMs) {
      trimStartMs = Math.max(0, trimEndMs - 10);
      startInp.value = String(trimStartMs);
    }
    if (trimEndMs - trimStartMs > SHUTTER_MAX_MS) {
      trimStartMs = trimEndMs - SHUTTER_MAX_MS;
      startInp.value = String(trimStartMs);
    }
    drawWaveform();
  });

  normChk.addEventListener('change', () => {
    doNormalize = normChk.checked;
    drawWaveform();
  });

  dlg.querySelectorAll<HTMLButtonElement>('[data-preset]').forEach((btn) => {
    btn.addEventListener('click', () => {
      const id = btn.dataset.preset as PresetId;
      const preset = SHUTTER_PRESETS.find((p) => p.id === id);
      fullSamples = synthesizePreset(id);
      sourceName = `内置预设：${preset?.name ?? id}`;
      resetSliders();
      playSamples(0);
      setStatus(`已载入「${preset?.name ?? id}」预设`);
    });
  });

  fileInp.addEventListener('change', async () => {
    const file = fileInp.files?.[0];
    if (!file) return;
    try {
      setStatus('正在解码并重采样为 48 kHz Mono…');
      fullSamples = await decodeAudioFileTo48kMono(file);
      sourceName = file.name;
      resetSliders();
      playSamples(0);
      setStatus(`已导入 ${file.name}（自动截取前 ${Math.min(totalMs(), SHUTTER_MAX_MS)} ms）`);
    } catch (err) {
      setStatus(`音频解码失败：${err instanceof Error ? err.message : String(err)}`, true);
    }
  });

  $('#ss-play-1').addEventListener('click', () => playSamples(0));
  dlg.querySelectorAll<HTMLButtonElement>('[data-fps]').forEach((btn) => {
    btn.addEventListener('click', () => playSamples(Number(btn.dataset.fps)));
  });

  dlBtn.addEventListener('click', () => {
    const wav = encodeWav48kMono(getTrimmedSamples());
    const blob = new Blob([wav.buffer as ArrayBuffer], { type: 'audio/wav' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = `SHUTTER${slot}.WAV`;
    a.click();
    URL.revokeObjectURL(url);
    setStatus(`已导出 SHUTTER${slot}.WAV（${(wav.byteLength / 1024).toFixed(1)} KiB），请复制到 SD 卡 OM3MOD/ 目录`);
  });

  sdBtn.addEventListener('click', async () => {
    const picker = (window as unknown as { showDirectoryPicker?: (opts?: { mode?: string }) => Promise<FileSystemDirectoryHandle> }).showDirectoryPicker;
    if (!picker) {
      setStatus('当前浏览器不支持直接写卡，请点击左侧「下载 WAV」手动复制到 SD 卡 OM3MOD/ 目录', true);
      return;
    }
    try {
      const root = await picker({ mode: 'readwrite' });
      const dir = root.name.toUpperCase() === 'OM3MOD'
        ? root
        : await root.getDirectoryHandle('OM3MOD', { create: true });
      const fileName = `SHUTTER${slot}.WAV`;
      const fh = await dir.getFileHandle(fileName, { create: true });
      const writable = await fh.createWritable();
      const wav = encodeWav48kMono(getTrimmedSamples());
      await writable.write(wav.buffer as ArrayBuffer);
      await writable.close();
      setStatus(`已成功写入 SD 卡 OM3MOD/${fileName}（${(wav.byteLength / 1024).toFixed(1)} KiB）`);
    } catch (err) {
      if ((err as { name?: string })?.name === 'AbortError') return;
      setStatus(`写入 SD 卡失败：${err instanceof Error ? err.message : String(err)}`, true);
    }
  });

  dlg.addEventListener('close', () => {
    if (playCtx && playCtx.state !== 'closed') {
      playCtx.close().catch(() => {});
    }
    dlg.remove();
  });

  resetSliders();
}
