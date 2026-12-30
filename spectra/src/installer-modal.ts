// The E068 patcher runs entirely locally in both the web and desktop builds.
import { mountEp1 } from './ep1-installer';
import './ep1.css';

export const isEp1 = () => document.querySelector<HTMLSelectElement>('#camera-target')?.value === 'E068';
import { invoke } from '@tauri-apps/api/core';
import { listen, type UnlistenFn } from '@tauri-apps/api/event';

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
  bundle_source?: string | null;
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

export function isTauriRuntime(): boolean {
  return typeof window !== 'undefined' && '__TAURI_INTERNALS__' in window;
}

function fmtGb(bytes: number): string {
  const gb = bytes / (1024 * 1024 * 1024);
  return gb >= 10 ? `${gb.toFixed(1)} GB` : `${gb.toFixed(2)} GB`;
}

function formatOm3Files(files: string[]): string {
  const phf = files.filter((f) => /^P\d{2}\.PHF$/i.test(f));
  const rest = files.filter((f) => !/^P\d{2}\.(PHF|Y33)$/i.test(f));
  if (phf.length > 0) rest.push(`${phf.length} 卷物理胶片（Pxx.PHF/Y33）`);
  return rest.join('、') || '无';
}

function escapeHtml(s: string): string {
  return s
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');
}

type AppTab = 'darkroom' | 'installer';

let switchTabFn: ((tab: AppTab) => void) | null = null;

export function switchToInstallerTab(): void {
  switchTabFn?.('installer');
}

export function initInstallerTabs(onLicenses?: () => void): void {
  const isTauri = isTauriRuntime();
  const tabsNav = document.getElementById('app-tabs');
  const view = document.getElementById('installer-view');
  if (!tabsNav || !view) return;

  const camera = document.querySelector<HTMLSelectElement>('#camera-target')!;
  try {
    const savedCam = localStorage.getItem('spectra.camera') ?? localStorage.getItem('amberroom.camera') ?? localStorage.getItem('looklab.camera');
    if (savedCam === 'E068') camera.value = 'E068';
  } catch {}
  const ep = document.createElement('div');
  const syncCamera = () => {
    const ep1 = isEp1();
    document.body.dataset.camera = camera.value;
    ep.hidden = !ep1;
    const om = view.querySelector<HTMLElement>('[data-om3-workspace]');
    if (om) om.hidden = ep1;
  };
  camera.onchange = () => {
    try { localStorage.setItem('spectra.camera', camera.value); } catch {}
    syncCamera();
  };
  syncCamera();
  tabsNav.hidden = false;
  document.body.dataset.appTab = 'darkroom';

  // Hide redundant right-side "固件与安装" button now that it is a top-left tab
  const refLinks = document.querySelector<HTMLElement>('.mast .reference-links');
  if (refLinks) refLinks.hidden = true;

  // Wire desktop offline help button -> modal card (shown only in 固件安装 tab)
  const helpBtn = document.getElementById('desktop-help-btn');
  const helpDlg = document.getElementById('desktop-help-dialog') as HTMLDialogElement | null;
  if (helpBtn && helpDlg) {
    document.body.appendChild(helpDlg);
    helpBtn.addEventListener('click', () => {
      if (!helpDlg.open) helpDlg.showModal();
    });
    helpDlg.querySelector('[data-help-close]')?.addEventListener('click', () => helpDlg.close());
    helpDlg.addEventListener('click', (ev) => {
      if (ev.target === helpDlg) helpDlg.close();
    });
  }

  let mounted = false;
  let unlisten: UnlistenFn | null = null;

  const state = {
    tab: 'darkroom' as AppTab,
    mode: 'install' as 'install' | 'restore',
    bundleRoot: null as string | null,
    bundleSource: null as string | null,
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

  const q = <T extends HTMLElement>(sel: string) => view.querySelector(sel) as T;

  const updateTabButtons = () => {
    camera.disabled = state.busy;
    tabsNav.querySelectorAll<HTMLButtonElement>('[data-app-tab]').forEach((btn) => {
      const active = btn.dataset.appTab === state.tab;
      btn.classList.toggle('active', active);
      btn.setAttribute('aria-pressed', String(active));
      btn.disabled = state.busy && !active;
    });
  };

  const showError = (msg: string | null) => {
    if (!mounted) return;
    const box = q('[data-error]');
    box.classList.toggle('hidden', !msg);
    box.textContent = msg ?? '';
  };

  const render = () => {
    updateTabButtons();
    if (!mounted) return;

    const isRestore = state.mode === 'restore';
    q('.fw-mode-switch').dataset.mode = state.mode;
    view.querySelectorAll<HTMLButtonElement>('[data-mode-btn]').forEach((b) => {
      b.classList.toggle('active', b.dataset.modeBtn === state.mode);
      b.disabled = state.busy;
    });

    q('[data-card="release"]').classList.toggle('hidden', isRestore);
    q('[data-step-stock]').textContent = isRestore ? '1' : '2';
    q('[data-step-target]').textContent = isRestore ? '2' : '3';

    const hasReleases = state.releases.length > 0;
    q('[data-bundle-missing]').classList.toggle('hidden', hasReleases);
    q('[data-release-controls]').classList.toggle('hidden', !hasReleases);

    q('[data-change-bundle-zip]').parentElement?.classList.toggle('hidden', state.bundleSource === 'Spectra 内置');
    const sel = q<HTMLSelectElement>('[data-release-select]');
    sel.innerHTML = '';
    for (const r of state.releases) {
      const opt = document.createElement('option');
      opt.value = r.id;
      opt.textContent = `${r.name} ${r.version}`;
      if (r.id === state.selectedReleaseId) opt.selected = true;
      sel.appendChild(opt);
    }
    const cur = state.releases.find((r) => r.id === state.selectedReleaseId);
    const srcName = state.bundleSource
      ? state.bundleSource.split(/[\\/]/).pop() ?? state.bundleSource
      : '';
    q('[data-release-meta]').textContent = cur
      ? `${cur.has_om3mod ? 'DCOLYMP + OM3MOD' : 'DCOLYMP'}${srcName ? ` · ${srcName}` : ''}`
      : '';
    sel.disabled = state.busy || isRestore;

    const stockEl = q('[data-stock-status]');
    if (state.stockPath) {
      stockEl.innerHTML = `本地：<code>${escapeHtml(state.stockPath)}</code>`;
      q('[data-clear-stock]').classList.remove('hidden');
    } else {
      stockEl.textContent = '自动在线下载（229 MiB）';
      q('[data-clear-stock]').classList.add('hidden');
    }

    const list = q('[data-drive-list]');
    list.innerHTML = '';
    if (state.drives.length === 0 && !state.customDir) {
      list.innerHTML = '<div class="fw-empty-drives">请刷新读卡器，或手动选择 SD 卡根目录或本地文件夹。</div>';
    } else {
      for (const d of state.drives) {
        const btn = document.createElement('button');
        btn.type = 'button';
        btn.className = 'fw-drive-item' + (state.selectedIsSd && state.selectedTarget === d.path ? ' active' : '');
        btn.disabled = state.busy;
        const badge = d.has_om3mod
          ? '<span class="fw-badge">保留现有配方</span>'
          : '<span class="fw-badge new">新卡</span>';
        btn.innerHTML = `
          <span class="fw-drive-main"><strong>${escapeHtml(d.path)}</strong> ${escapeHtml(d.label || '可移动磁盘')}</span>
          <span class="fw-drive-sub">${fmtGb(d.free_bytes)} / ${fmtGb(d.total_bytes)} ${badge}</span>
        `;
        btn.onclick = () => {
          state.selectedTarget = d.path;
          state.selectedIsSd = true;
          render();
        };
        list.appendChild(btn);
      }
      if (state.customDir) {
        const btn = document.createElement('button');
        btn.type = 'button';
        btn.className = 'fw-drive-item' + (!state.selectedIsSd && state.selectedTarget === state.customDir ? ' active' : '');
        btn.disabled = state.busy;
        btn.innerHTML = `
          <span class="fw-drive-main"><strong>本地目录</strong> ${escapeHtml(state.customDir)}</span>
          <span class="fw-drive-sub">生成 DCOLYMP + OM3MOD + restore 文件夹</span>
        `;
        btn.onclick = () => {
          state.selectedTarget = state.customDir;
          state.selectedIsSd = false;
          render();
        };
        list.appendChild(btn);
      }
    }

    const canRun =
      isTauri &&
      !state.busy &&
      Boolean(state.selectedTarget) &&
      (isRestore || (Boolean(state.bundleRoot) && Boolean(state.selectedReleaseId)));
    const runBtn = q<HTMLButtonElement>('[data-run]');
    runBtn.disabled = !canRun;
    runBtn.textContent = !isTauri
      ? '请使用 Spectra 桌面版写入'
      : state.busy
        ? '正在处理…'
        : isRestore
          ? '写入原厂 1.1 恢复固件'
          : state.selectedIsSd
            ? '开始写入 SD 卡'
            : '生成刷机文件';

    view.querySelectorAll<HTMLButtonElement>(
      '[data-pick-bundle-zip],[data-pick-bundle],[data-change-bundle-zip],[data-change-bundle],[data-pick-stock],[data-clear-stock],[data-refresh-drives],[data-pick-out]',
    ).forEach((b) => {
      b.disabled = !isTauri || state.busy;
    });
  };

  const applyInit = (init: InitState) => {
    state.bundleRoot = init.bundle_root;
    state.bundleSource = init.bundle_source ?? init.bundle_root;
    state.releases = init.releases;
    if (init.releases.length > 0 && !init.releases.some((r) => r.id === state.selectedReleaseId)) {
      state.selectedReleaseId = init.releases[0].id;
    }
    if (init.local_stock_path && !state.stockPath) {
      state.stockPath = init.local_stock_path;
    }
    state.drives = init.drives;
    if (!state.selectedTarget) {
      if (init.drives.length > 0) {
        state.selectedTarget = init.drives[0].path;
        state.selectedIsSd = true;
      } else {
        state.customDir = init.default_out_dir;
        state.selectedTarget = init.default_out_dir;
        state.selectedIsSd = false;
      }
    }
    render();
  };

  const loadInit = async (customRoot?: string) => {
    showError(null);
    if (!isTauri) {
      render();
      return;
    }
    try {
      const init = await invoke<InitState>('get_init_state', {
        customBundleRoot: customRoot ?? null,
      });
      applyInit(init);
    } catch (e) {
      showError(String(e));
    }
  };

  const refreshDrives = async () => {
    if (!isTauri) return;
    try {
      state.drives = await invoke<DriveInfo[]>('list_drives');
      if (state.selectedIsSd && !state.drives.some((d) => d.path === state.selectedTarget)) {
        state.selectedTarget = state.drives[0]?.path ?? state.customDir;
        state.selectedIsSd = state.drives.length > 0;
      } else if (!state.selectedIsSd && state.drives.length > 0 && !state.selectedTarget) {
        state.selectedTarget = state.drives[0].path;
        state.selectedIsSd = true;
      }
      render();
    } catch { /* ignore */ }
  };

  const mountView = async () => {
    if (mounted) {
      await refreshDrives();
      return;
    }
    mounted = true;
    view.innerHTML = `
      <div class="fw-inst-container" data-om3-workspace>
        <header class="fw-page-head">
          <h2>OM-3 固件安装与恢复</h2>
        </header>

        ${!isTauri ? `
        <div class="fw-web-notice">
          浏览器模式无法写卡，请使用桌面版 <code>Spectra Windows / macOS</code>。
          <a href="https://github.com/SengokuCola/Nostalgia-OM/releases" target="_blank" rel="noopener">前往下载</a>
        </div>` : ''}

        <div class="fw-mode-switch" data-mode="install">
          <button type="button" class="fw-mode-btn active" data-mode-btn="install">安装 Nostalgia 固件</button>
          <button type="button" class="fw-mode-btn" data-mode-btn="restore">恢复原厂 1.1 固件</button>
        </div>

        <section class="fw-card" data-card="release">
          <div class="fw-card-head">
            <span class="fw-step">1</span>
            <strong>固件套件</strong>
            <span class="fw-meta" data-release-meta></span>
          </div>
          <div class="fw-missing hidden" data-bundle-missing>
            <span>请选择 <code>Nostalgia-OM3-*.zip</code> 或固件目录</span>
            <div class="fw-btn-group">
              <button type="button" class="fw-btn" data-pick-bundle-zip>导入旧版补丁包…</button>
              <button type="button" class="fw-btn" data-pick-bundle>选择目录…</button>
            </div>
          </div>
          <div class="fw-row hidden" data-release-controls>
            <select class="fw-select" data-release-select></select>
            <div class="fw-btn-group">
              <button type="button" class="fw-btn" data-change-bundle-zip>导入旧版补丁包…</button>
              <button type="button" class="fw-btn" data-change-bundle>选择目录…</button>
            </div>
          </div>
        </section>

        <section class="fw-card">
          <div class="fw-card-head">
            <span class="fw-step" data-step-stock>2</span>
            <strong>原厂 1.1 固件</strong>
          </div>
          <div class="fw-row">
            <div class="fw-status-text" data-stock-status>自动在线下载（229 MiB）</div>
            <div class="fw-btn-group">
              <button type="button" class="fw-btn" data-pick-stock>本地选择…</button>
              <button type="button" class="fw-btn hidden" data-clear-stock>改用自动下载</button>
            </div>
          </div>
        </section>

        <section class="fw-card">
          <div class="fw-card-head">
            <span class="fw-step" data-step-target>3</span>
            <strong>写入目标</strong>
            <div class="fw-btn-group fw-head-right">
              <button type="button" class="fw-btn" data-refresh-drives>刷新 SD 卡</button>
              <button type="button" class="fw-btn" data-pick-out>选择 SD 卡或文件夹…</button>
            </div>
          </div>
          <div class="fw-drives" data-drive-list></div>
        </section>

        <div class="fw-error hidden" data-error></div>

        <div class="fw-progress hidden" data-progress>
          <div class="fw-progress-head">
            <span data-progress-msg>准备中…</span>
            <span data-progress-pct>0%</span>
          </div>
          <div class="fw-progress-track"><div class="fw-progress-bar" data-progress-bar></div></div>
        </div>

        <div class="fw-result hidden" data-result>
          <strong class="fw-result-title">写入并校验完成</strong>
          <p class="fw-result-text" data-result-summary></p>
          <p class="fw-result-tip">刷写：插回 OM-3 → 关机<strong>按住 OK 开机</strong> → 指示灯常亮约 5 分钟转闪烁后关机。</p>
          <div class="fw-btn-group">
            <button type="button" class="fw-btn" data-open-target>打开目标目录</button>
            <button type="button" class="fw-btn" data-open-restore>打开原厂备份</button>
          </div>
        </div>

        <footer class="fw-page-foot">
          <div class="fw-foot-links">
            <a href="https://github.com/SengokuCola/Nostalgia-OM/releases" target="_blank" rel="noopener">下载 Spectra</a>
            <span>·</span>
            <a href="https://github.com/SengokuCola/Nostalgia-OM/blob/main/docs/FAQ.md" target="_blank" rel="noopener">常见问题</a>
            ${onLicenses ? '<span>·</span><button type="button" class="link" data-licenses>RAW 开源许可</button>' : ''}
          </div>
          <button type="button" class="fw-btn primary fw-run-btn" data-run>开始写入 SD 卡</button>
        </footer>
      </div>
    `;

    view.append(ep);
    mountEp1(ep, pending => { state.busy = pending; updateTabButtons(); },
      isTauri ? bytes => invoke<string | null>('save_ep1_zip', bytes) : undefined);
    syncCamera();
    view.querySelectorAll<HTMLButtonElement>('[data-mode-btn]').forEach((b) => {
      b.onclick = () => {
        state.mode = (b.dataset.modeBtn as 'install' | 'restore') ?? 'install';
        showError(null);
        render();
      };
    });
    q<HTMLSelectElement>('[data-release-select]').onchange = (e) => {
      state.selectedReleaseId = (e.target as HTMLSelectElement).value;
      render();
    };
    const pickBundleZip = async () => {
      const zipPath = await invoke<string | null>('pick_bundle_zip');
      if (zipPath) await loadInit(zipPath);
    };
    const pickBundleDir = async () => {
      const dir = await invoke<string | null>('pick_bundle_dir');
      if (dir) await loadInit(dir);
    };
    q('[data-pick-bundle-zip]').onclick = pickBundleZip;
    q('[data-change-bundle-zip]').onclick = pickBundleZip;
    q('[data-pick-bundle]').onclick = pickBundleDir;
    q('[data-change-bundle]').onclick = pickBundleDir;

    q('[data-pick-stock]').onclick = async () => {
      const f = await invoke<string | null>('pick_stock_file');
      if (f) {
        state.stockPath = f;
        showError(null);
        render();
      }
    };
    q('[data-clear-stock]').onclick = () => {
      state.stockPath = null;
      render();
    };
    q('[data-refresh-drives]').onclick = () => void refreshDrives();
    q('[data-pick-out]').onclick = async () => {
      const dir = await invoke<string | null>('pick_output_dir');
      if (dir) {
        state.customDir = dir;
        state.selectedTarget = dir;
        state.selectedIsSd = false;
        render();
      }
    };
    q('[data-open-target]').onclick = () => {
      if (state.lastReport) void invoke('open_in_explorer', { path: state.lastReport.target_dir });
    };
    q('[data-open-restore]').onclick = () => {
      if (state.lastReport) void invoke('open_in_explorer', { path: state.lastReport.restore_path });
    };
    const licBtn = view.querySelector<HTMLButtonElement>('[data-licenses]');
    if (licBtn && onLicenses) {
      licBtn.onclick = () => {
        if (!state.busy) onLicenses();
      };
    }

    q('[data-run]').onclick = async () => {
      if (!state.selectedTarget) return;
      state.busy = true;
      state.lastReport = null;
      showError(null);
      q('[data-result]').classList.add('hidden');
      q('[data-progress]').classList.remove('hidden');
      q('[data-progress-msg]').textContent = '准备中…';
      q('[data-progress-pct]').textContent = '0%';
      q<HTMLElement>('[data-progress-bar]').style.width = '0%';
      render();

      try {
        const report = await invoke<WriteReport>('run_install', {
          req: {
            bundle_root: state.bundleRoot ?? '',
            release_id: state.selectedReleaseId,
            stock_path: state.stockPath,
            target_dir: state.selectedTarget,
            is_sd_card: state.selectedIsSd,
            mode: state.mode,
          },
        });
        state.lastReport = report;
        const om3Note =
          state.mode === 'restore'
            ? '已将原厂 1.1 固件写入 DCOLYMP/E1479999.BIN。'
            : report.preserved_user_profiles
              ? `已更新系统模块（${formatOm3Files(report.written_om3mod_files)}），并自动保留了您原有的个人胶片配方。`
              : `已写入 DCOLYMP 固件与 OM3MOD 默认胶片模块（${formatOm3Files(report.written_om3mod_files)}）。`;
        q('[data-result-summary]').textContent = `目标位置：${report.target_dir}。${om3Note}`;
        q('[data-result]').classList.remove('hidden');
      } catch (e) {
        showError(String(e));
      } finally {
        state.busy = false;
        render();
      }
    };

    if (isTauri && !unlisten) {
      unlisten = await listen<ProgressEvent>('install-progress', (ev) => {
        const p = ev.payload;
        q('[data-progress-msg]').textContent = p.message;
        const pct = Math.max(0, Math.min(100, Math.round(p.percent)));
        q('[data-progress-pct]').textContent = `${pct}%`;
        q<HTMLElement>('[data-progress-bar]').style.width = `${pct}%`;
      });
    }

    await loadInit();
  };

  const switchTab = (tab: AppTab) => {
    if (state.busy || state.tab === tab) return;
    state.tab = tab;
    document.body.dataset.appTab = tab;
    view.hidden = tab !== 'installer';
    updateTabButtons();
    if (tab === 'installer') {
      void mountView();
    }
  };

  switchTabFn = switchTab;

  tabsNav.querySelectorAll<HTMLButtonElement>('[data-app-tab]').forEach((btn) => {
    btn.onclick = () => {
      const next = (btn.dataset.appTab as AppTab) ?? 'darkroom';
      switchTab(next);
    };
  });

  updateTabButtons();
}
