import { om3NameProblem } from '../om3';
import { cloneLook, type Look } from '../pack';
import { exportPhysicalCubeLut, type PhysicalProgress } from './engine';
import {
  PHYSICAL_CATEGORIES,
  PHYSICAL_STOCKS,
  defaultPhysicalParams,
  getStockSpec,
  type ComputeMode,
  type InversionMethod,
  type PhysicalParams,
} from './types';

let active = false;
let boundLook: Look | null = null;
let fallbackParams: PhysicalParams = defaultPhysicalParams();
let lastRenderMs = 0;
let dirty = true;
let renderRequested = false;
let autoRenderTimer = 0;
let cachedModes = new Set<ComputeMode>();

interface HostHooks {
  onChange: () => void;
  onLookMutated: () => void;
  onCreatePhysicalRoll: (look: Look) => void;
  getCanvas: () => HTMLCanvasElement | null;
  getPhotoName: () => string;
  toast: (msg: string, kind?: 'ok' | 'err') => void;
}
let host: HostHooks | null = null;

export function isPhysicalMode(): boolean {
  return active;
}

export function getPhysicalParams(): PhysicalParams {
  return boundLook?.physical ?? fallbackParams;
}

/** Bind a cabinet/bank Look (with look.physical) to the right-hand Physical Darkroom deck. */
export function bindPhysicalLook(look: Look): void {
  const sameLook = boundLook === look;
  boundLook = look;
  if (!look.physical) look.physical = defaultPhysicalParams();
  if (!sameLook) {
    dirty = true;
    scheduleAutoRender(0);
  }
  if (active) renderDeckPanel();
}

function formatMsShort(ms: number): string {
  if (ms >= 1000) return `${(ms / 1000).toFixed(2)} s`;
  return `${ms.toFixed(1)} ms`;
}

function formatRenderMs(ms: number): string {
  if (!ms) return '就绪';
  return formatMsShort(ms);
}

function modeShortLabel(m: ComputeMode, isInstant: boolean): string {
  if (isInstant) return '一次成像 37段';
  if (m === 'om3_h10_fast') return '快速';
  if (m === 'full') return '真实 · 原始';
  return '真实';
}

function ensureTimingPill(): HTMLElement | null {
  const hostEl = document.querySelector('#preview .pv-wrap') ?? document.querySelector('.viewer');
  if (!hostEl) return null;
  let pill = document.getElementById('phys-viewer-timing');
  if (!pill) {
    pill = document.createElement('div');
    pill.id = 'phys-viewer-timing';
    pill.style.cssText =
      'position:absolute;bottom:10px;left:10px;z-index:6;padding:5px 11px;border-radius:999px;' +
      'background:rgba(16,16,20,0.82);backdrop-filter:blur(6px);color:#e8f5ee;font-size:12px;' +
      'font-family:ui-monospace,SFMono-Regular,Consolas,monospace;border:1px solid rgba(255,255,255,0.14);' +
      'pointer-events:none;letter-spacing:0.2px;line-height:1.2;';
    hostEl.append(pill);
  } else if (pill.parentElement !== hostEl) {
    hostEl.append(pill);
  }
  return pill;
}

function syncDirtyUi(): void {
  const params = getPhysicalParams();
  const spec = getStockSpec(params.stockId);
  const modeTag = modeShortLabel(params.computeMode, spec.kind === 'instant');
  const briefTrait = spec.subtitle.split(' · ')[0];
  const stockMeta = document.getElementById('stock-phys-meta');
  if (stockMeta) stockMeta.hidden = !active;
  const metaInfo = document.getElementById('phys-meta-info');
  if (metaInfo) metaInfo.textContent = `ISO ${spec.iso} · ${briefTrait}`;
  const timing = document.getElementById('phys-timing');
  if (timing) {
    timing.textContent = dirty ? '待显影' : formatRenderMs(lastRenderMs);
    timing.title = !dirty && spec.kind !== 'instant' && params.computeMode === 'om3_h10_fast'
      ? '算法 C：半分辨率 81 波段真 RAW 物理显影 + 全分辨率亮度高频与三色染料云颗粒融合'
      : '';
    timing.classList.toggle('is-dirty', dirty);
  }
  const pill = ensureTimingPill();
  if (pill) {
    pill.hidden = !active;
    pill.textContent = dirty
      ? `${modeTag} · 显影中…`
      : `${modeTag} · ${formatRenderMs(lastRenderMs)}`;
  }
}

export function markPhysicalDirty(): void {
  dirty = true;
  syncDirtyUi();
}

export function consumePhysicalRenderRequest(): boolean {
  if (!renderRequested) return false;
  renderRequested = false;
  return true;
}

export function setPhysicalCachedModes(modes: ReadonlySet<ComputeMode>): void {
  cachedModes = new Set(modes);
  document.querySelectorAll<HTMLButtonElement>('#physical-deck .phys-seg button[data-mode]').forEach((b) => {
    const m = b.dataset.mode;
    const baseLabel = b.dataset.label || b.textContent || '';
    const isCached = m === 'real'
      ? (cachedModes.has('isp_equiv') || cachedModes.has('full'))
      : cachedModes.has(m as ComputeMode);
    b.textContent = isCached ? `✓ ${baseLabel}` : baseLabel;
    b.classList.toggle('is-cached', isCached);
  });
}

export function requestPhysicalRender(): void {
  clearTimeout(autoRenderTimer);
  renderRequested = true;
  const timing = document.getElementById('phys-timing');
  if (timing) timing.textContent = '显影中…';
  host?.onChange();
}

function scheduleAutoRender(delayMs = 0): void {
  clearTimeout(autoRenderTimer);
  if (delayMs <= 0) {
    requestPhysicalRender();
  } else {
    autoRenderTimer = window.setTimeout(() => requestPhysicalRender(), delayMs);
  }
}

let progressOverlay: HTMLElement | null = null;

function ensureProgressOverlay(): HTMLElement {
  if (progressOverlay) return progressOverlay;
  const el = document.createElement('div');
  el.className = 'phys-progress-overlay';
  el.hidden = true;
  el.innerHTML = `
    <div class="phys-progress-card">
      <div class="phys-progress-stages">
        <span data-st="1">① 曝光</span>
        <span data-st="2">② 冲洗</span>
        <span data-st="3">③ 印相</span>
      </div>
      <div class="phys-progress-bar"><i id="phys-progress-fill"></i></div>
      <div class="phys-progress-meta">
        <span id="phys-progress-label">准备显影…</span>
        <b id="phys-progress-pct">0%</b>
      </div>
    </div>
  `;
  document.querySelector('.viewer')?.append(el);
  progressOverlay = el;
  return el;
}

export function showPhysicalProgress(p: PhysicalProgress | null): void {
  const el = ensureProgressOverlay();
  if (!p) {
    el.hidden = true;
    return;
  }
  el.hidden = false;
  const fill = el.querySelector<HTMLElement>('#phys-progress-fill');
  const lbl = el.querySelector<HTMLElement>('#phys-progress-label');
  const pct = el.querySelector<HTMLElement>('#phys-progress-pct');
  if (fill) fill.style.width = `${p.pct}%`;
  if (lbl) lbl.textContent = p.label;
  if (pct) pct.textContent = `${p.pct}%`;
  el.querySelectorAll<HTMLElement>('[data-st]').forEach((sp) => {
    const s = Number(sp.dataset.st);
    sp.classList.toggle('is-active', s === p.stage);
    sp.classList.toggle('is-done', s < p.stage || p.pct >= 100);
  });
}

export function notifyPhysicalRenderMs(ms: number): void {
  lastRenderMs = ms;
  dirty = false;
  showPhysicalProgress(null);
  syncDirtyUi();
}

export function setPhysicalMode(on: boolean): void {
  const changed = active !== on;
  active = on;
  document.body.dataset.mode = on ? 'physical' : 'om3';
  const deck = document.getElementById('physical-deck');
  if (deck) deck.hidden = !on;
  const stockMeta = document.getElementById('stock-phys-meta');
  if (stockMeta) stockMeta.hidden = !on;
  const pill = document.getElementById('phys-viewer-timing');
  if (pill) pill.hidden = !on;
  if (on) renderDeckPanel();
  if (changed) host?.onChange();
}

function triggerDownload(filename: string, blob: Blob): void {
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  document.body.append(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 2000);
}

function exportJpg(): void {
  const cv = host?.getCanvas();
  if (!cv) { host?.toast('当前没有可导出的预览照片', 'err'); return; }
  const p = getPhysicalParams();
  const spec = getStockSpec(p.stockId);
  const base = (host?.getPhotoName() || 'photo').replace(/\.[^.]+$/, '');
  cv.toBlob((blob) => {
    if (!blob) return;
    triggerDownload(`${base}_${spec.id}.jpg`, blob);
    host?.toast(`已导出 ${boundLook?.name || spec.name} 成片 JPG`);
  }, 'image/jpeg', 0.94);
}

function exportLut(): void {
  const res = exportPhysicalCubeLut(getPhysicalParams());
  if (!res) {
    host?.toast('一次成像模式不支持导出 .cube 3D LUT', 'err');
    return;
  }
  triggerDownload(res.filename, new Blob([res.content], { type: 'text/plain;charset=utf-8' }));
  host?.toast(`已导出 33³ LUT: ${res.filename}`);
}

function syncLegacyFallback(look: Look, p: PhysicalParams): void {
  const spec = getStockSpec(p.stockId);
  if (p.enableGrain) look.film_grain = spec.iso >= 400 ? 2 : 1;
  else delete look.film_grain;
  if (p.enableHalation) look.halation = spec.halationStrength >= 0.5 ? 4 : 1;
  else delete look.halation;
}

function renderDeckPanel(): void {
  const root = document.getElementById('physical-deck');
  if (!root) return;
  const params = getPhysicalParams();
  const spec = getStockSpec(params.stockId);
  const isInstant = spec.kind === 'instant';

  root.innerHTML = '';
  syncDirtyUi();

  const update = (patch: Partial<PhysicalParams>, rerenderDeck = false, debounceMs = 0) => {
    const next: PhysicalParams = { ...getPhysicalParams(), ...patch };
    if (boundLook) {
      boundLook.physical = next;
      syncLegacyFallback(boundLook, next);
      host?.onLookMutated();
    } else {
      fallbackParams = next;
    }
    dirty = true;
    if (rerenderDeck) renderDeckPanel();
    else syncDirtyUi();
    scheduleAutoRender(debounceMs);
  };

  // Stock emulsion selector (allows changing base Datasheet inside this roll)
  const secStock = document.createElement('section');
  secStock.className = 'phys-sec';
  secStock.innerHTML = '<div class="phys-sec-title">物理底片乳剂 & 模拟引擎</div>';

  const stockField = document.createElement('label');
  stockField.className = 'phys-field';
  const stockSel = document.createElement('select');
  stockSel.setAttribute('aria-label', '官方 Datasheet 胶卷乳剂');
  for (const cat of PHYSICAL_CATEGORIES) {
    const groupStocks = PHYSICAL_STOCKS.filter((s) => s.category === cat.id);
    if (!groupStocks.length) continue;
    const grp = document.createElement('optgroup');
    grp.label = cat.label;
    for (const s of groupStocks) {
      const o = document.createElement('option');
      o.value = s.id;
      o.textContent = `${s.name} (ISO ${s.iso})`;
      o.selected = params.stockId === s.id;
      grp.append(o);
    }
    stockSel.append(grp);
  }
  stockSel.onchange = () => {
    const nextSpec = getStockSpec(stockSel.value);
    update({ stockId: nextSpec.id, computeMode: nextSpec.defaultComputeMode }, true);
  };
  stockField.append(stockSel);
  secStock.append(stockField);

  if (!isInstant) {
    const isFast = params.computeMode === 'om3_h10_fast';
    const isRawFull = params.computeMode === 'full';
    const seg = document.createElement('div');
    seg.className = 'phys-seg';
    seg.style.display = 'grid';
    seg.style.gridTemplateColumns = 'repeat(2, 1fr)';
    seg.style.gap = '4px';

    const btnReal = document.createElement('button');
    btnReal.type = 'button';
    btnReal.dataset.mode = 'real';
    btnReal.dataset.label = '真实';
    const realCached = cachedModes.has('isp_equiv') || cachedModes.has('full');
    btnReal.textContent = realCached ? '✓ 真实' : '真实';
    btnReal.classList.toggle('is-cached', realCached);
    btnReal.setAttribute('aria-pressed', String(!isFast));
    btnReal.onclick = () => {
      if (!isFast) return;
      update({ computeMode: 'isp_equiv' }, true);
    };

    const btnFast = document.createElement('button');
    btnFast.type = 'button';
    btnFast.dataset.mode = 'om3_h10_fast';
    btnFast.dataset.label = '快速';
    const fastCached = cachedModes.has('om3_h10_fast');
    btnFast.textContent = fastCached ? '✓ 快速' : '快速';
    btnFast.classList.toggle('is-cached', fastCached);
    btnFast.setAttribute('aria-pressed', String(isFast));
    btnFast.onclick = () => {
      if (isFast) return;
      update({ computeMode: 'om3_h10_fast' }, true);
    };

    seg.append(btnReal, btnFast);
    secStock.append(seg);

    if (!isFast) {
      const swRow = document.createElement('div');
      swRow.className = 'phys-switch-row';
      const swLeft = document.createElement('span');
      swLeft.className = 'phys-switch-label';
      swLeft.append('原始算法');
      const info = document.createElement('span');
      info.className = 'phys-info-icon';
      info.textContent = 'i';
      info.setAttribute('aria-label', '使用未加速算法，理论上得到的结果一致，不影响机内处理');
      info.dataset.tip = '使用未加速算法，理论上得到的结果一致，不影响机内处理';
      swLeft.append(info);
      const swInp = document.createElement('input');
      swInp.type = 'checkbox';
      swInp.className = 'phys-switch';
      swInp.setAttribute('aria-label', '启用原始算法');
      swInp.checked = isRawFull;
      swInp.onchange = () => {
        update({ computeMode: swInp.checked ? 'full' : 'isp_equiv' }, true);
      };
      swRow.append(swLeft, swInp);
      secStock.append(swRow);
    }
  }
  root.append(secStock);

  // Stage 1: Optical Exposure
  const sec1 = document.createElement('section');
  sec1.className = 'phys-sec';
  sec1.innerHTML = '<div class="phys-sec-title">阶段一 · 曝光（纯光学）</div>';

  if (!isInstant) {
    const invLabel = document.createElement('label');
    invLabel.className = 'phys-field';
    invLabel.innerHTML = '<span>频谱猜色方案</span>';
    const invSel = document.createElement('select');
    const invOpts: [InversionMethod, string][] = [
      ['usgs', 'USGS 自然光谱库 (自然材质先验)'],
      ['layer_sep', '物理层分离 (Smits 81段等价极速)'],
      ['hanatos', 'Hanatos 精密表 (12³ Sigmoid 多项式)'],
    ];
    for (const [val, txt] of invOpts) {
      const o = document.createElement('option');
      o.value = val; o.textContent = txt; o.selected = params.inversion === val;
      invSel.append(o);
    }
    invSel.onchange = () => update({ inversion: invSel.value as InversionMethod });
    invLabel.append(invSel);
    sec1.append(invLabel);
  }

  // EV slider
  const evRow = document.createElement('div');
  evRow.className = 'phys-slider-row';
  const evOut = document.createElement('output');
  evOut.textContent = `${params.exposureEv >= 0 ? '+' : ''}${params.exposureEv.toFixed(1)} EV`;
  const evTop = document.createElement('div');
  evTop.className = 'phys-row-top';
  evTop.append(Object.assign(document.createElement('span'), { textContent: '曝光补偿 (EV)' }), evOut);
  const evInp = document.createElement('input');
  evInp.type = 'range'; evInp.min = '-2.0'; evInp.max = '2.0'; evInp.step = '0.1'; evInp.value = String(params.exposureEv);
  evInp.oninput = () => {
    const v = parseFloat(evInp.value);
    evOut.textContent = `${v >= 0 ? '+' : ''}${v.toFixed(1)} EV`;
    update({ exposureEv: v }, false, 120);
  };
  evRow.append(evTop, evInp);
  sec1.append(evRow);

  const addCheck = (parent: HTMLElement, label: string, checked: boolean, onChange: (v: boolean) => void, title?: string) => {
    const lbl = document.createElement('label');
    lbl.className = 'phys-check';
    if (title) lbl.title = title;
    const cb = document.createElement('input');
    cb.type = 'checkbox'; cb.checked = checked;
    cb.onchange = () => onChange(cb.checked);
    lbl.append(cb, Object.assign(document.createElement('span'), { textContent: label }));
    parent.append(lbl);
  };

  const meteringTip: Record<typeof spec.category, string> = {
    color_neg: '彩色负片：参考机身原曝光 + 冲扫甜区温和提亮，夜景自动保护不拉灰',
    cinema: '电影卷：参考机身原曝光 + 克制配光，强夜景保护以留住 2383 深黑位与 800T 红光晕',
    slide: '反转片：高度忠实机身原曝光，仅在极端高光/欠曝时轻微保护，保留浓郁反差与黑位',
    instant: '一次成像：适配窄宽容度相纸，参考机身原曝光并保护夜景暗调',
  };
  addCheck(sec1, '胶片智能测光（保机身曝光 & 夜景）', params.autoExposure, (v) => update({ autoExposure: v }), meteringTip[spec.category]);
  addCheck(sec1, '① 乳剂光学散射 (三层 MTF)', params.enableMtf, (v) => update({ enableMtf: v }));
  addCheck(sec1, '② 物理光晕 (片基全反射 TIR)', params.enableHalation, (v) => update({ enableHalation: v }));
  root.append(sec1);

  // Stage 2: Chemical Development
  const sec2 = document.createElement('section');
  sec2.className = 'phys-sec';
  sec2.innerHTML = '<div class="phys-sec-title">阶段二 · 冲洗（化学显影）</div>';

  const dirRow = document.createElement('div');
  dirRow.className = 'phys-slider-row';
  const dirOut = document.createElement('output');
  dirOut.textContent = `${params.dirScale.toFixed(2)}×`;
  const dirTop = document.createElement('div');
  dirTop.className = 'phys-row-top';
  dirTop.append(Object.assign(document.createElement('span'), { textContent: '色彩浓度 (DIR 层间抑制)' }), dirOut);
  const dirInp = document.createElement('input');
  dirInp.type = 'range'; dirInp.min = '0.0'; dirInp.max = '3.0'; dirInp.step = '0.1'; dirInp.value = String(params.dirScale);
  dirInp.oninput = () => {
    const v = parseFloat(dirInp.value);
    dirOut.textContent = `${v.toFixed(2)}×`;
    update({ dirScale: v }, false, 120);
  };
  dirRow.append(dirTop, dirInp);
  sec2.append(dirRow);

  addCheck(sec2, '③ 显影邻接效应 (Eberhard 微反差)', params.enableAdjacency, (v) => update({ enableAdjacency: v }));
  addCheck(sec2, `④ 物理染色颗粒 (ISO ${spec.iso} 细度)`, params.enableGrain, (v) => update({ enableGrain: v }));
  root.append(sec2);

  // Stage 3: Optical Printing
  const sec3 = document.createElement('section');
  sec3.className = 'phys-sec';
  sec3.innerHTML = `
    <div class="phys-sec-title">阶段三 · 印相（光学转正片）</div>
    <div class="phys-paper-info"><span>匹配相纸 / 受像层</span><b>${spec.paperLabel}</b></div>
  `;
  if (isInstant) {
    addCheck(sec3, '植物 / 紫花光谱补光', params.instantSemantic, (v) => update({ instantSemantic: v }));
  }
  root.append(sec3);

  // Actions Footer
  const actions = document.createElement('div');
  actions.className = 'phys-actions';

  const btnClone = document.createElement('button');
  btnClone.type = 'button';
  btnClone.className = 'phys-render-full';
  btnClone.textContent = '另存为新卷';
  btnClone.onclick = () => {
    const baseName = (boundLook?.name || spec.om3Name).slice(0, 11);
    const rawName = window.prompt('输入新物理胶卷名称（≤15 英文字符，可装入胶片盒写入 SD 卡）：', `${baseName} 2`);
    if (!rawName || !rawName.trim()) return;
    const trimmed = rawName.trim();
    const err = om3NameProblem(trimmed);
    if (err) { host?.toast(err, 'err'); return; }
    const copy = boundLook ? cloneLook(boundLook) : cloneLook({
      name: trimmed, notes: '', kind: 'colour',
      hue: Array(12).fill(0), light: Array(12).fill(0), sat: Array(12).fill(0),
      grain: 'off', wb: null, effect: null, vignette: 0, art_effect: 'off',
      tone: { highlights: 0, shadows: 0, midtones: 0, blacks: 0, whites: 0 }, advice: {},
    });
    copy.name = trimmed;
    copy.physical = { ...getPhysicalParams() };
    delete copy.origin;
    host?.onCreatePhysicalRoll(copy);
    host?.toast(`已创建新物理胶卷「${trimmed}」，可点击 ＋ 装入当前胶片盒`);
  };

  const btnJpg = document.createElement('button');
  btnJpg.type = 'button';
  btnJpg.textContent = '导出成片 JPG';
  btnJpg.onclick = exportJpg;

  const btnLut = document.createElement('button');
  btnLut.type = 'button';
  btnLut.textContent = '导出 .cube LUT';
  btnLut.disabled = isInstant;
  btnLut.onclick = exportLut;

  actions.append(btnJpg, btnLut, btnClone);
  root.append(actions);
  syncDirtyUi();
}

export function initPhysicalMode(hooks: HostHooks): void {
  host = hooks;
  document.body.dataset.mode = 'om3';
}
