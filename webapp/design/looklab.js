import { startLookLab, workbench } from "../src/main";
import { filmOf } from "../src/om3films";
import { previewToneLut } from "../src/tone";
import { drawRollLabel } from "../src/boxlabel";
const fields = [
  ["highlights", "高光"], ["midtones", "中间调"], ["shadows", "阴影"],
  ["whites", "白位"], ["blacks", "黑位"],
];
const get = id => document.getElementById(id);
const number = index => String(index + 1).padStart(2, "0");
const signed = value => value > 0 ? "+" + value : String(value);
const wheel = get("wheel");
let parameter = 0;
const controls = fields.map(([, label], index) => {
  const button = document.createElement("button");
  button.className = "control";
  const readout = document.createElement("span");
  button.append(label, readout);
  button.onclick = () => {
    parameter = index;
    syncDial();
    wheel.focus({preventScroll:true});
  };
  get("controls").append(button);
  return {button, readout};
});
function syncDial() {
  const tone = workbench.selected()?.tone;
  controls.forEach(({button, readout}, index) => {
    button.disabled = !tone;
    readout.textContent = tone ? signed(tone[fields[index][0]]) : "—";
    button.setAttribute("aria-pressed", index === parameter);
  });
  const [key, label] = fields[parameter];
  const value = tone?.[key] ?? 0;
  wheel.setAttribute("aria-disabled", String(!tone));
  wheel.tabIndex = tone ? 0 : -1;
  get("reset").disabled = !tone;
  wheel.setAttribute("aria-label", label);
  wheel.setAttribute("aria-valuenow", value);
  wheel.setAttribute("aria-valuetext", signed(value));
  wheel.style.setProperty("--angle", (value * 18) + "deg");
  get("up").disabled = !tone || value === 7;
  get("down").disabled = !tone || value === -7;
}
function setTone(value) {
  const tone = workbench.selected()?.tone;
  const key = fields[parameter][0];
  value = Math.min(7, Math.max(-7, value));
  if (!tone || tone[key] === value) return;
  workbench.setTone(key, value, Boolean(drag));
  if (!drag) workbench.finishTone();
}
function step(amount) { if (workbench.selected()) setTone(workbench.selected().tone[fields[parameter][0]] + amount); }
get("up").onclick = () => step(1);
get("down").onclick = () => step(-1);
wheel.onkeydown = event => {
  if (["ArrowUp","ArrowRight","ArrowDown","ArrowLeft","Home","End"].includes(event.key)) {
    event.preventDefault();
    if (event.key === "Home") setTone(-7);
    else if (event.key === "End") setTone(7);
    else step(["ArrowUp","ArrowRight"].includes(event.key) ? 1 : -1);
  }
};
function dialAngle(event) {
  const bounds = wheel.getBoundingClientRect();
  return Math.atan2(event.clientX - bounds.left - bounds.width / 2, bounds.top + bounds.height / 2 - event.clientY) * 180 / Math.PI;
}
let drag;
wheel.onpointerdown = event => {
  if (event.button !== 0 || drag || !workbench.selected()) return;
  wheel.focus();
  drag = {id: event.pointerId, last: dialAngle(event), value: workbench.selected()?.tone[fields[parameter][0]]};
  wheel.setPointerCapture(event.pointerId);
};
wheel.onpointermove = event => {
  if (drag?.id !== event.pointerId) return;
  const angle = dialAngle(event);
  const delta = (angle - drag.last + 540) % 360 - 180;
  drag.last = angle;
  drag.value = Math.min(7, Math.max(-7, drag.value + delta / 18));
  setTone(Math.round(drag.value));
};
wheel.onlostpointercapture = () => { drag = undefined; workbench.finishTone(); };

function drawCurve() {
  const canvas = get("curve");
  const w = canvas.clientWidth, h = canvas.clientHeight;
  const scale = devicePixelRatio || 1;
  canvas.width = w * scale;
  canvas.height = h * scale;
  const ctx = canvas.getContext("2d");
  ctx.scale(scale, scale);
  ctx.strokeStyle = "#969d97";
  ctx.beginPath();
  for (let i = 0; i <= 4; i++) {
    ctx.moveTo(w*i/4,0); ctx.lineTo(w*i/4,h);
    ctx.moveTo(0,h*i/4); ctx.lineTo(w,h*i/4);
  }
  ctx.stroke();
  ctx.beginPath();
  if (!workbench.selected()) return;
  const lut = previewToneLut(workbench.selected().tone, 128);
  lut.forEach((y,i) => ctx.lineTo(w*i/128, h-1-y*(h-2)));
  ctx.lineWidth = 2;
  ctx.strokeStyle = "#2b342e";
  ctx.stroke();
}

let displayedLabel;
function syncLabel(look) {
  const label = look?.boxLabel;
  const canvas = get("stock-label");
  const caption = get("stock-caption");
  const definition = JSON.stringify([look?.name, label]);
  if (definition === displayedLabel) return;
  displayedLabel = definition;
  get("stock-label-button").hidden = !look;
  get("stock").classList.toggle("custom-label", Boolean(label));
  caption.hidden = !label?.caption;
  caption.textContent = label?.caption ?? "";
  if (look) {
    const tile = drawRollLabel(look, 192);
    canvas.width = tile.width;
    canvas.height = tile.height;
    canvas.classList.toggle("native-label", tile.classList.contains("native-label"));
    canvas.getContext("2d").drawImage(tile, 0, 0);
  }
}

get("stock-label-button").onclick = get("edit-label").onclick = workbench.editStockLabel;

function syncWorkbench() {
  workbench.renderShelf();
  const look = workbench.selected();
  get("edit-label").hidden = !look;
  syncLabel(look);
  const film = look && filmOf(look);
  get("stock").dataset.process = film?.group ?? "";
  get("film-id").textContent = workbench.slot() < 0 ? "库藏胶卷" : "FILM " + number(workbench.slot());
  get("film-name").textContent = look ? look.name || "未命名" : "空位";
  get("film-type").textContent = !look ? "" : film?.group === "slide" ? "彩色反转片" : film?.group === "neg" ? "彩色负片" : "胶片配方";
  syncDial();
  drawCurve();
}

get("new-roll").onclick = workbench.newRoll;
get("browse-films").onclick = workbench.films;
get("reset-library").onclick = workbench.resetLibrary;
get("delete-roll").onclick = workbench.deleteRoll;
get("choose").onclick = () => {
  get("film-dialog").showModal();
  document.querySelector("#list li.sel")?.focus();
};
get("list").addEventListener("keydown", event => {
  if (event.target.matches("li.look") && ["Enter", " "].includes(event.key)) {
    event.preventDefault();
    event.target.click();
  }
});
get("list").addEventListener("click", event => {
  if (event.target.closest("li.look") && !event.target.closest("button")) {
    get("film-dialog").close();
  }
});
get("reset").onclick = workbench.resetTone;
get("undo").onclick = workbench.undo;
get("redo").onclick = workbench.redo;
get("export").onclick = workbench.exportBank;
get("write-card").onclick = workbench.quickToCard;
get("firmware-help").onclick = workbench.install;
get("file").onchange = workbench.onFile;
get("photo").onchange = workbench.onPhoto;
get("grade").onchange = workbench.onGrade;
const importGradeBtn = get("import-grade");
if (importGradeBtn) importGradeBtn.onclick = () => get("grade").click();
const menu = get("tools-menu");
menu.querySelectorAll("[data-command]").forEach(button => {
  button.onclick = () => workbench[button.dataset.command]();
});
document.addEventListener("click", event => {
  if (!menu.contains(event.target) || event.target.closest(".tool-items button")) menu.open = false;
});
menu.addEventListener("keydown", event => {
  if (event.key === "Escape") { menu.open = false; menu.querySelector("summary").focus(); }
});
const views = [...document.querySelectorAll(".view-switch [data-view]")];
views.forEach(button => {
  button.onclick = () => {
    if (button.disabled) return;
    const pv = get("preview");
    if (button.dataset.view === "split-prev") {
      pv.dataset.view = "split";
      pv.dataset.compare = "prev";
    } else {
      pv.dataset.view = button.dataset.view;
      delete pv.dataset.compare;
    }
    views.forEach(other => other.setAttribute("aria-pressed", other === button));
    pv.dispatchEvent(new Event("viewchange"));
  };
});

function mountZoom(preview) {
  const wrap = preview.querySelector(".pv-wrap");
  const viewport = preview.querySelector(".pv-viewport");
  const frame = viewport.firstElementChild;
  const button = get("zoom");
  const MIN_SCALE = 1;
  const MAX_SCALE = 8;
  const DOUBLE_CLICK_SCALE = 2.5;
  const STEP_FACTOR = 1.25;

  let scale = 1;
  let tx = 0;
  let ty = 0;
  let detailActive = false;
  let spaceHeld = false;
  let pan = null;

  // Floating HUD for zoom readout & quick recenter/step controls
  const hud = document.createElement("div");
  hud.className = "pv-zoom-hud";
  hud.setAttribute("role", "toolbar");
  hud.setAttribute("aria-label", "缩放控制");
  const zoomOutBtn = document.createElement("button");
  zoomOutBtn.type = "button";
  zoomOutBtn.textContent = "−";
  zoomOutBtn.title = "缩小（−）";
  zoomOutBtn.setAttribute("aria-label", "缩小");
  const zoomReadout = document.createElement("button");
  zoomReadout.type = "button";
  zoomReadout.className = "pv-zoom-readout";
  zoomReadout.title = "点击回中并适应窗口（0）";
  const zoomInBtn = document.createElement("button");
  zoomInBtn.type = "button";
  zoomInBtn.textContent = "＋";
  zoomInBtn.title = "放大（+）";
  zoomInBtn.setAttribute("aria-label", "放大");
  const recenterBtn = document.createElement("button");
  recenterBtn.type = "button";
  recenterBtn.className = "pv-zoom-reset";
  recenterBtn.textContent = "回中";
  recenterBtn.title = "重置缩放并回中（0 / 双击）";
  hud.append(zoomOutBtn, zoomReadout, zoomInBtn, recenterBtn);
  wrap.append(hud);

  const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));

  function clampOffset(nextScale, nextTx, nextTy) {
    if (nextScale <= MIN_SCALE + 1e-4) return { x: 0, y: 0 };
    const baseW = frame.offsetWidth;
    const baseH = frame.offsetHeight;
    const vpW = viewport.clientWidth;
    const vpH = viewport.clientHeight;
    if (!baseW || !baseH || !vpW || !vpH) return { x: 0, y: 0 };
    const maxX = Math.max(0, (baseW * nextScale - vpW) / 2);
    const maxY = Math.max(0, (baseH * nextScale - vpH) / 2);
    return {
      x: clamp(nextTx, -maxX, maxX),
      y: clamp(nextTy, -maxY, maxY),
    };
  }

  function applyTransform(animate = false) {
    const zoomed = scale > MIN_SCALE + 1e-3;
    if (!zoomed) {
      scale = MIN_SCALE;
      tx = 0;
      ty = 0;
    } else {
      const c = clampOffset(scale, tx, ty);
      tx = c.x;
      ty = c.y;
    }
    frame.classList.toggle("is-animating", animate);
    frame.style.setProperty("--zoom", String(scale));
    frame.style.setProperty("--tx", `${tx.toFixed(2)}px`);
    frame.style.setProperty("--ty", `${ty.toFixed(2)}px`);

    // Keep split divider knob vertically centered in the visible viewport
    const baseH = frame.offsetHeight;
    if (zoomed && baseH > 0) {
      const knobPct = clamp(50 + (-ty / scale / baseH) * 100, 10, 90);
      frame.style.setProperty("--knob-y", `${knobPct.toFixed(2)}%`);
    } else {
      frame.style.setProperty("--knob-y", "50%");
    }

    preview.dataset.zoom = String(zoomed);
    viewport.tabIndex = zoomed ? 0 : -1;
    if (detailActive !== zoomed) {
      detailActive = zoomed;
      workbench.showPreviewDetail(zoomed);
    }

    const pct = `${Math.round(scale * 100)}%`;
    zoomReadout.textContent = pct;
    hud.classList.toggle("is-visible", zoomed);
    zoomOutBtn.disabled = !zoomed;
    zoomInBtn.disabled = scale >= MAX_SCALE - 1e-3;

    button.textContent = zoomed ? "回中" : "放大";
    button.setAttribute("aria-pressed", String(zoomed));
    button.title = zoomed
      ? `当前 ${pct}，点击回中适应窗口（滚轮缩放 / 拖拽平移 / 快捷键 0）`
      : "放大查看细节（滚轮缩放 / 双击照片）";
  }

  function zoomAt(nextScale, clientX, clientY, animate = false) {
    const target = clamp(nextScale, MIN_SCALE, MAX_SCALE);
    const rect = viewport.getBoundingClientRect();
    const mx = clientX - (rect.left + rect.width / 2);
    const my = clientY - (rect.top + rect.height / 2);
    const ratio = target / scale;
    const nextTx = mx - (mx - tx) * ratio;
    const nextTy = my - (my - ty) * ratio;
    scale = target;
    tx = nextTx;
    ty = nextTy;
    applyTransform(animate);
  }

  function zoomCenter(nextScale, animate = true) {
    const rect = viewport.getBoundingClientRect();
    zoomAt(nextScale, rect.left + rect.width / 2, rect.top + rect.height / 2, animate);
  }

  function recenter(animate = true) {
    scale = MIN_SCALE;
    tx = 0;
    ty = 0;
    applyTransform(animate);
  }

  // Expose reset hook for photo switching
  preview._resetZoom = () => recenter(false);

  button.onclick = () => {
    if (scale > MIN_SCALE + 1e-3) recenter(true);
    else zoomCenter(DOUBLE_CLICK_SCALE, true);
  };
  zoomOutBtn.onclick = () => zoomCenter(scale / STEP_FACTOR, true);
  zoomInBtn.onclick = () => zoomCenter(scale * STEP_FACTOR, true);
  zoomReadout.onclick = () => recenter(true);
  recenterBtn.onclick = () => recenter(true);

  // Wheel zoom anchored at cursor (supports both mouse wheel and trackpad pinch)
  viewport.addEventListener("wheel", event => {
    if (!frame.offsetWidth || !frame.offsetHeight) return;
    event.preventDefault();
    let dy = event.deltaY;
    if (event.deltaMode === 1) dy *= 32;
    else if (event.deltaMode === 2) dy *= viewport.clientHeight || 400;
    const sensitivity = event.ctrlKey ? 0.008 : 0.0018;
    const factor = Math.exp(-dy * sensitivity);
    let next = scale * factor;
    if (next < 1.03 && dy > 0) next = MIN_SCALE;
    zoomAt(next, event.clientX, event.clientY, false);
  }, { passive: false });

  // Double-click: zoom in at pointer or recenter if already zoomed
  viewport.addEventListener("dblclick", event => {
    if (event.target.closest(".divider")) return;
    if (scale > MIN_SCALE + 1e-3) recenter(true);
    else zoomAt(DOUBLE_CLICK_SCALE, event.clientX, event.clientY, true);
  });

  // Drag pan (left button when zoomed on non-divider, or middle button / Space+left anytime when zoomed)
  viewport.addEventListener("pointerdown", event => {
    const zoomed = scale > MIN_SCALE + 1e-3;
    if (!zoomed) return;
    const isMiddle = event.button === 1;
    const isSpaceLeft = event.button === 0 && spaceHeld;
    const isLeftPan = event.button === 0 && !event.target.closest(".divider");
    if (!isMiddle && !isSpaceLeft && !isLeftPan) return;
    if (isMiddle || isSpaceLeft) event.stopPropagation();
    pan = { id: event.pointerId, x: event.clientX, y: event.clientY, tx, ty };
    viewport.classList.add("is-panning");
    viewport.setPointerCapture(event.pointerId);
    event.preventDefault();
  }, true);
  viewport.addEventListener("pointermove", event => {
    if (!pan || pan.id !== event.pointerId) return;
    tx = pan.tx + (event.clientX - pan.x);
    ty = pan.ty + (event.clientY - pan.y);
    applyTransform(false);
  });
  const endPan = () => {
    if (!pan) return;
    pan = null;
    viewport.classList.remove("is-panning");
  };
  viewport.addEventListener("pointerup", endPan);
  viewport.addEventListener("pointercancel", endPan);
  viewport.addEventListener("lostpointercapture", endPan);

  // Prevent browser auto-scroll on middle-click inside viewport
  viewport.addEventListener("auxclick", event => {
    if (event.button === 1) event.preventDefault();
  });

  // Keyboard shortcuts: Space to force pan, 0 to recenter, +/- to zoom, arrows to pan when focused
  const isTyping = el => el && (el.matches("input, textarea, select, [contenteditable='true']") || el.closest("dialog[open]"));
  window.addEventListener("keydown", event => {
    if (isTyping(event.target)) return;
    if (event.code === "Space" && scale > MIN_SCALE + 1e-3 && !event.repeat) {
      spaceHeld = true;
      viewport.classList.add("is-space-pan");
      if (document.activeElement === viewport || preview.contains(document.activeElement)) event.preventDefault();
      return;
    }
    if (event.ctrlKey || event.metaKey || event.altKey) return;
    if (event.key === "0") {
      if (scale > MIN_SCALE + 1e-3) { event.preventDefault(); recenter(true); }
    } else if (event.key === "+" || event.key === "=") {
      event.preventDefault(); zoomCenter(scale * STEP_FACTOR, true);
    } else if (event.key === "-") {
      if (scale > MIN_SCALE + 1e-3) { event.preventDefault(); zoomCenter(scale / STEP_FACTOR, true); }
    }
  });
  window.addEventListener("keyup", event => {
    if (event.code === "Space") {
      spaceHeld = false;
      viewport.classList.remove("is-space-pan");
    }
  });
  viewport.addEventListener("keydown", event => {
    if (scale <= MIN_SCALE + 1e-3) return;
    const step = event.shiftKey ? 120 : 48;
    if (event.key === "ArrowLeft") { tx += step; applyTransform(false); event.preventDefault(); }
    else if (event.key === "ArrowRight") { tx -= step; applyTransform(false); event.preventDefault(); }
    else if (event.key === "ArrowUp") { ty += step; applyTransform(false); event.preventDefault(); }
    else if (event.key === "ArrowDown") { ty -= step; applyTransform(false); event.preventDefault(); }
  });

  // Re-clamp transform when viewport or frame resizes (e.g. window resize or aspect ratio change)
  const ro = new ResizeObserver(() => {
    if (scale > MIN_SCALE + 1e-3) applyTransform(false);
  });
  ro.observe(viewport);
  ro.observe(frame);

  applyTransform(false);
}

function mountPreview() {
  workbench.buildPreview("taxi");
  const preview = get("preview");
  mountZoom(preview);
  const wrap = preview.querySelector(".pv-wrap");
  const options = preview.querySelector(".pv-opts");
  const viewerHead = document.querySelector(".viewer-head");
  const rawControls = get("raw-controls");
  const rawBase = get("raw-base");

  // Move photo metadata (#frame-name & #raw-base) to subtle top-left overlay inside .pv-wrap
  const metaOverlay = document.createElement("div");
  metaOverlay.className = "pv-meta-overlay";
  const frameName = get("frame-name");
  if (frameName) metaOverlay.append(frameName);
  if (rawBase) {
    rawBase.hidden = true;
    metaOverlay.append(rawBase);
  }
  if (wrap) wrap.append(metaOverlay);

  if (options && viewerHead) {
    const viewSwitch = viewerHead.querySelector(".view-switch");
    const photoActions = options.querySelector(".photo-actions");
    if (rawControls) {
      options.insertBefore(rawControls, photoActions);
    }
    if (viewSwitch) {
      const rightGroup = document.createElement("div");
      rightGroup.className = "pv-bar-right";
      rightGroup.append(viewSwitch);
      if (photoActions) rightGroup.append(photoActions);
      options.append(rightGroup);
    }
    viewerHead.remove();
  }
  preview.querySelector(".thumbs").before(options);
}

function showPhoto(name) {
  const preview = get("preview");
  if (preview._resetZoom) preview._resetZoom();
  else if (preview.dataset.zoom === "true") get("zoom").click();
  const frameName = get("frame-name");
  frameName.textContent = name;
  frameName.title = name;
}

export function startDarkroom(resources = {}) {
  new ResizeObserver(drawCurve).observe(get("curve"));
  startLookLab({ ...resources, sync: syncWorkbench, photoChanged: showPhoto }, mountPreview);
}
