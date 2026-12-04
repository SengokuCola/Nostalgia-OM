import './style.css';
import { invoke } from '@tauri-apps/api/core';
import { listen } from '@tauri-apps/api/event';

interface ReleaseInfo {
  id: string;
  name: string;
  version: string;
  description: string;
  stock_file: string;
  stock_size: number;
  has_om3mod: boolean;
  dir: string;
}

interface DriveInfo {
  path: string;
  label: string;
  total_bytes: number;
  free_bytes: number;
  has_om3mod: boolean;
  has_dcim: boolean;
}

interface InitState {
  bundle_root: string | null;
  releases: ReleaseInfo[];
  local_stock_path: string | null;
  drives: DriveInfo[];
  default_out_dir: string;
}

interface ProgressEvent {
  stage: string;
  percent: number;
  message: string;
}

interface WriteReport {
  version: string;
  target_dir: string;
  restore_path: string;
  preserved_user_profiles: boolean;
  written_om3mod_files: string[];
}

const el = <T extends HTMLElement>(id: string) => document.getElementById(id) as T;

const state = {
  mode: 'install' as 'install' | 'restore',
  bundleRoot: null as string | null,
  releases: [] as ReleaseInfo[],
  selectedReleaseId: '',
  stockPath: null as string | null,
  drives: [] as DriveInfo[],
  selectedTarget: null as string | null,
  selectedIsSd: false,
  customDir: null as string | null,
  busy: false,
  lastReport: null as WriteReport | null,
};

function fmtGb(bytes: number): string {
  const gb = bytes / (1024 * 1024 * 1024);
  return gb >= 10 ? `${gb.toFixed(1)} GB` : `${gb.toFixed(2)} GB`;
}

function showError(msg: string | null) {
  const box = el<HTMLElement>('error-box');
  if (!msg) {
    box.classList.add('hidden');
    box.textContent = '';
  } else {
    box.classList.remove('hidden');
    box.textContent = msg;
  }
}

function renderAll() {
  // Mode buttons & sliding thumb
  const isRestore = state.mode === 'restore';
  el('mode-switch').dataset.mode = state.mode;
  el('mode-install').classList.toggle('active', !isRestore);
  el('mode-restore').classList.toggle('active', isRestore);

  // Hide release card in restore mode & renumber step badges
  el('card-release').classList.toggle('hidden', isRestore);
  el('step-stock').textContent = isRestore ? '1' : '2';
  el('step-target').textContent = isRestore ? '2' : '3';

  // Releases
  const hasReleases = state.releases.length > 0;
  el('bundle-missing').classList.toggle('hidden', hasReleases);
  el('release-controls').classList.toggle('hidden', !hasReleases);

  const select = el<HTMLSelectElement>('release-select');
  select.innerHTML = '';
  for (const r of state.releases) {
    const opt = document.createElement('option');
    opt.value = r.id;
    opt.textContent = `${r.name} ${r.version}`;
    if (r.id === state.selectedReleaseId) opt.selected = true;
    select.appendChild(opt);
  }
  const cur = state.releases.find((r) => r.id === state.selectedReleaseId);
  el('release-meta').textContent = cur ? (cur.has_om3mod ? 'DCOLYMP + OM3MOD' : 'DCOLYMP') : '';
  select.disabled = state.busy || isRestore;

  // Stock firmware status
  const stockLine = el('stock-status');
  if (state.stockPath) {
    stockLine.innerHTML = `本地：<code>${escapeHtml(state.stockPath)}</code>`;
    el('btn-clear-stock').classList.remove('hidden');
  } else {
    stockLine.textContent = '自动从 OM 官方服务器下载（约 229 MiB）';
    el('btn-clear-stock').classList.add('hidden');
  }

  // Unified target list: detected SD cards + optional custom folder
  const driveList = el('drive-list');
  driveList.innerHTML = '';

  for (const d of state.drives) {
    const isSel = state.selectedIsSd && state.selectedTarget === d.path;
    const item = document.createElement('div');
    item.className = 'drive-item' + (isSel ? ' selected' : '');
    item.innerHTML = `
      <div class="drive-main">
        <span class="drive-letter">${escapeHtml(d.path)}</span>
        <div>
          <div><strong>${escapeHtml(d.label)}</strong></div>
          <div class="meta-text">可用 ${fmtGb(d.free_bytes)} / 共 ${fmtGb(d.total_bytes)}</div>
        </div>
      </div>
      <div class="drive-badges">
        ${d.has_om3mod ? '<span class="badge ok">已有 OM3MOD · 保留配方</span>' : ''}
        ${d.has_dcim ? '<span class="badge">相机卡</span>' : ''}
      </div>
    `;
    item.addEventListener('click', () => {
      if (state.busy) return;
      state.selectedTarget = d.path;
      state.selectedIsSd = true;
      renderAll();
    });
    driveList.appendChild(item);
  }

  if (state.customDir) {
    const isSel = !state.selectedIsSd && state.selectedTarget === state.customDir;
    const item = document.createElement('div');
    item.className = 'drive-item' + (isSel ? ' selected' : '');
    item.innerHTML = `
      <div class="drive-main">
        <span class="drive-letter">目录</span>
        <div>
          <div><strong>自定义输出目录</strong></div>
          <div class="meta-text">${escapeHtml(state.customDir)}</div>
        </div>
      </div>
      <div class="drive-badges">
        <span class="badge">本地目录</span>
      </div>
    `;
    item.addEventListener('click', () => {
      if (state.busy) return;
      state.selectedTarget = state.customDir;
      state.selectedIsSd = false;
      renderAll();
    });
    driveList.appendChild(item);
  }

  if (state.drives.length === 0 && !state.customDir) {
    const empty = document.createElement('div');
    empty.className = 'drive-empty';
    empty.textContent = '未检测到 SD 卡，插卡后点击「刷新」或「选择目录」。';
    driveList.appendChild(empty);
  }

  // Primary action button
  const btnStart = el<HTMLButtonElement>('btn-start');
  btnStart.textContent =
    state.mode === 'restore'
      ? state.busy
        ? '写入中…'
        : '写入原厂固件'
      : state.busy
        ? '制作中…'
        : '开始制作';

  const hasTarget = Boolean(state.selectedTarget && state.selectedTarget.trim());
  const readyForMode =
    isRestore || (Boolean(state.bundleRoot) && Boolean(state.selectedReleaseId));
  btnStart.disabled = state.busy || !readyForMode || !hasTarget;
  el<HTMLButtonElement>('btn-refresh-drives').disabled = state.busy;
  el<HTMLButtonElement>('btn-pick-folder').disabled = state.busy;
  el<HTMLButtonElement>('btn-pick-stock').disabled = state.busy;
  el<HTMLButtonElement>('btn-pick-bundle').disabled = state.busy;
}

function escapeHtml(s: string): string {
  return s
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;');
}

async function loadInit(customBundleRoot?: string) {
  try {
    showError(null);
    const data = await invoke<InitState>('get_init_state', {
      customBundleRoot: customBundleRoot ?? null,
    });
    state.bundleRoot = data.bundle_root;
    state.releases = data.releases;
    state.selectedReleaseId = data.releases[0]?.id ?? '';
    state.stockPath = data.local_stock_path;
    state.drives = data.drives;
    if (data.drives.length > 0) {
      state.selectedTarget = data.drives[0].path;
      state.selectedIsSd = true;
    } else if (!state.customDir) {
      state.customDir = data.default_out_dir;
      state.selectedTarget = state.customDir;
      state.selectedIsSd = false;
    }
    renderAll();
  } catch (err) {
    showError(String(err));
  }
}

async function refreshDrives() {
  try {
    const drives = await invoke<DriveInfo[]>('list_drives');
    state.drives = drives;
    if (drives.length > 0) {
      if (!state.selectedIsSd || !drives.some((d) => d.path === state.selectedTarget)) {
        state.selectedTarget = drives[0].path;
        state.selectedIsSd = true;
      }
    } else if (state.selectedIsSd) {
      state.selectedTarget = state.customDir;
      state.selectedIsSd = false;
    }
    renderAll();
  } catch (err) {
    showError(String(err));
  }
}

async function startInstall() {
  if (state.mode === 'install' && (!state.bundleRoot || !state.selectedReleaseId)) return;
  const targetDir = state.selectedTarget;
  if (!targetDir) return;

  state.busy = true;
  state.lastReport = null;
  showError(null);
  el('result-box').classList.add('hidden');
  el('progress-box').classList.remove('hidden');
  el('progress-label').textContent = '正在准备…';
  el('progress-pct').textContent = '0%';
  el('progress-fill').style.width = '0%';
  renderAll();

  try {
    const report = await invoke<WriteReport>('run_install', {
      req: {
        bundle_root: state.bundleRoot ?? '',
        release_id: state.selectedReleaseId,
        stock_path: state.stockPath,
        target_dir: targetDir,
        is_sd_card: state.selectedIsSd,
        mode: state.mode,
      },
    });
    state.lastReport = report;
    el('result-box').classList.remove('hidden');
    el('result-heading').textContent =
      state.mode === 'restore' ? '原厂 1.1 恢复固件已写入' : `刷机卡制作完成（${report.version}）`;

    const formatOm3Files = (files: string[]): string => {
      const phf = files.filter((f) => /^P\d{2}\.PHF$/i.test(f));
      const rest = files.filter((f) => !/^P\d{2}\.(PHF|Y33)$/i.test(f));
      if (phf.length > 0) rest.push(`${phf.length} 卷物理胶片（Pxx.PHF/Y33）`);
      return rest.join('、') || '无';
    };
    const om3Note =
      state.mode === 'restore'
        ? '已将原厂 1.1 固件写入 DCOLYMP/E1479999.BIN。'
        : report.preserved_user_profiles
          ? `已更新系统模块（${formatOm3Files(report.written_om3mod_files)}），并自动保留了您原有的个人胶片配方。`
          : `已写入 DCOLYMP 固件与 OM3MOD 默认胶片模块（${formatOm3Files(report.written_om3mod_files)}）。`;
    el('result-summary').textContent = `目标位置：${report.target_dir}。${om3Note}`;
  } catch (err) {
    showError(String(err));
  } finally {
    state.busy = false;
    renderAll();
  }
}

async function bootstrap() {
  await listen<ProgressEvent>('install-progress', (ev) => {
    const { percent, message } = ev.payload;
    el('progress-box').classList.remove('hidden');
    el('progress-label').textContent = message;
    const clamped = Math.max(0, Math.min(100, Math.round(percent)));
    el('progress-pct').textContent = `${clamped}%`;
    el('progress-fill').style.width = `${clamped}%`;
  });

  el('mode-install').addEventListener('click', () => {
    if (state.busy) return;
    state.mode = 'install';
    renderAll();
  });
  el('mode-restore').addEventListener('click', () => {
    if (state.busy) return;
    state.mode = 'restore';
    renderAll();
  });

  // Allow dragging horizontally on the mode switch to slide between modes
  const modeSwitch = el('mode-switch');
  let dragStartX: number | null = null;
  modeSwitch.addEventListener('pointerdown', (e) => {
    if (state.busy) return;
    dragStartX = e.clientX;
  });
  window.addEventListener('pointerup', (e) => {
    if (dragStartX === null || state.busy) return;
    const dx = e.clientX - dragStartX;
    dragStartX = null;
    if (Math.abs(dx) >= 18) {
      state.mode = dx > 0 ? 'restore' : 'install';
      renderAll();
    }
  });

  el<HTMLSelectElement>('release-select').addEventListener('change', (e) => {
    state.selectedReleaseId = (e.target as HTMLSelectElement).value;
    renderAll();
  });

  el('btn-refresh-drives').addEventListener('click', refreshDrives);

  el('btn-pick-bundle').addEventListener('click', async () => {
    const picked = await invoke<string | null>('pick_bundle_dir');
    if (picked) {
      await loadInit(picked);
    }
  });

  el('btn-pick-stock').addEventListener('click', async () => {
    const picked = await invoke<string | null>('pick_stock_file');
    if (picked) {
      state.stockPath = picked;
      renderAll();
    }
  });

  el('btn-clear-stock').addEventListener('click', () => {
    state.stockPath = null;
    renderAll();
  });

  el('btn-pick-folder').addEventListener('click', async () => {
    const picked = await invoke<string | null>('pick_output_dir');
    if (picked) {
      state.customDir = picked;
      state.selectedTarget = picked;
      state.selectedIsSd = false;
      renderAll();
    }
  });

  el('btn-start').addEventListener('click', startInstall);

  el('btn-open-target').addEventListener('click', () => {
    if (state.lastReport) {
      invoke('open_in_explorer', { path: state.lastReport.target_dir });
    }
  });
  el('btn-open-restore').addEventListener('click', () => {
    if (state.lastReport) {
      invoke('open_in_explorer', { path: state.lastReport.restore_path });
    }
  });

  await loadInit();
}

bootstrap();
