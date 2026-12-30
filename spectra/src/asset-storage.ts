import { storageName } from './storage-name';
import { isTauriRuntime } from './installer-modal';
import { clearWebThumbCache, getWebGalleryStats, purgeLegacyGalleryBlobs } from './gallery-store';

export interface FsDirectoryHandle {
  readonly kind: 'directory';
  readonly name: string;
  getFileHandle(name: string, options?: { create?: boolean }): Promise<FsWritableFileHandle>;
  getDirectoryHandle(name: string, options?: { create?: boolean }): Promise<FsDirectoryHandle>;
  removeEntry(name: string): Promise<void>;
  entries?(): AsyncIterableIterator<[string, { kind: 'file' | 'directory'; name: string }]>;
  queryPermission?(desc?: { mode?: 'read' | 'readwrite' }): Promise<'granted' | 'denied' | 'prompt'>;
  requestPermission?(desc?: { mode?: 'read' | 'readwrite' }): Promise<'granted' | 'denied' | 'prompt'>;
}

interface FsWritableFileHandle {
  readonly kind: 'file';
  readonly name: string;
  getFile(): Promise<File>;
  createWritable(): Promise<{
    write(data: string | Blob | ArrayBuffer): Promise<void>;
    close(): Promise<void>;
  }>;
}

export interface TauriStorageInfo {
  dataDir: string;
  defaultDir: string;
  isCustom: boolean;
  hasCabinet: boolean;
  cabinetBytes: number;
  cabinetUpdatedMs: number | null;
  backupCount: number;
  galleryCount: number;
  missingGalleryCount: number;
  thumbCacheBytes: number;
}

interface TauriDirInspectResult {
  path: string;
  exists: boolean;
  writable: boolean;
  hasCabinet: boolean;
  cabinetBytes: number;
  galleryCount: number;
}

export type StorageBadgeState = 'disk' | 'needs-auth' | 'browser';

export interface StorageCallbacks {
  getCabinetJson: () => string;
  applyCabinetJson: (raw: string) => void;
  reloadGallery: () => Promise<void>;
  toast: (message: string, kind?: 'err' | 'ok') => void;
  onStatusChange?: (state: StorageBadgeState, title: string) => void;
}

const WEB_HANDLE_DB = 'spectra.storage.handles.v1';
const WEB_HANDLE_STORE = 'handles';
const WEB_DATA_DIR_KEY = 'data-dir';
const CABINET_FILE = 'cabinet.json';
const BACKUP_DIR = 'backups';
const MAX_WEB_BACKUPS = 5;
const WEB_BACKUP_INTERVAL_MS = 300_000;

let callbacks: StorageCallbacks | null = null;
let readyForDiskWrite = false;
let webDirHandle: FsDirectoryHandle | null = null;
let webDirGranted = false;
let lastWebBackupAt = 0;

// Serialized coalescing write queue so rapid edits never interleave out-of-order
let writeChain: Promise<void> = Promise.resolve();
let queuedCabinetRaw: string | null = null;

function formatBytes(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

function formatTime(ms: number | null | undefined): string {
  if (!ms) return '暂无';
  const d = new Date(ms);
  return Number.isNaN(d.getTime()) ? '暂无' : d.toLocaleString('zh-CN', { hour12: false });
}

function escapeHtml(s: string): string {
  return s
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');
}

function supportsWebDirectoryPicker(): boolean {
  return (
    typeof window !== 'undefined' &&
    typeof (window as unknown as { showDirectoryPicker?: unknown }).showDirectoryPicker === 'function'
  );
}

// ---------------------------------------------------------------- Web handle persistence

async function openHandleDb(): Promise<IDBDatabase> {
  const name = await storageName(WEB_HANDLE_DB);
  return new Promise((resolve, reject) => {
    const req = indexedDB.open(name, 1);
    req.onupgradeneeded = () => {
      if (!req.result.objectStoreNames.contains(WEB_HANDLE_STORE)) {
        req.result.createObjectStore(WEB_HANDLE_STORE);
      }
    };
    req.onsuccess = () => resolve(req.result);
    req.onerror = () => reject(req.error);
  });
}

async function loadSavedWebDirHandle(): Promise<FsDirectoryHandle | null> {
  if (typeof indexedDB === 'undefined') return null;
  try {
    const db = await openHandleDb();
    try {
      return await new Promise<FsDirectoryHandle | null>((resolve, reject) => {
        const tx = db.transaction(WEB_HANDLE_STORE, 'readonly');
        const req = tx.objectStore(WEB_HANDLE_STORE).get(WEB_DATA_DIR_KEY);
        req.onsuccess = () => resolve((req.result as FsDirectoryHandle | undefined) ?? null);
        req.onerror = () => reject(req.error);
      });
    } finally {
      db.close();
    }
  } catch {
    return null;
  }
}

async function saveWebDirHandle(handle: FsDirectoryHandle | null): Promise<void> {
  if (typeof indexedDB === 'undefined') return;
  const db = await openHandleDb();
  try {
    await new Promise<void>((resolve, reject) => {
      const tx = db.transaction(WEB_HANDLE_STORE, 'readwrite');
      const store = tx.objectStore(WEB_HANDLE_STORE);
      if (handle) store.put(handle, WEB_DATA_DIR_KEY);
      else store.delete(WEB_DATA_DIR_KEY);
      tx.oncomplete = () => resolve();
      tx.onerror = () => reject(tx.error);
      tx.onabort = () => reject(tx.error);
    });
  } finally {
    db.close();
  }
}

async function readCabinetFromWebDir(dir: FsDirectoryHandle): Promise<{ raw: string; size: number; lastModified: number } | null> {
  try {
    const fh = await dir.getFileHandle(CABINET_FILE);
    const file = await fh.getFile();
    const raw = await file.text();
    return { raw, size: file.size, lastModified: file.lastModified };
  } catch (err) {
    if ((err as { name?: string })?.name === 'NotFoundError') return null;
    throw err;
  }
}

async function createWebCabinetBackup(dir: FsDirectoryHandle, label: string, force: boolean): Promise<void> {
  const now = Date.now();
  if (!force && now - lastWebBackupAt < WEB_BACKUP_INTERVAL_MS) return;
  const existing = await readCabinetFromWebDir(dir);
  if (!existing) return;
  lastWebBackupAt = now;
  try {
    const bdir = await dir.getDirectoryHandle(BACKUP_DIR, { create: true });
    const name = `cabinet-${label}-${Math.floor(now / 1000)}.json`;
    const fh = await bdir.getFileHandle(name, { create: true });
    const w = await fh.createWritable();
    await w.write(existing.raw);
    await w.close();

    // Prune older backups beyond MAX_WEB_BACKUPS
    if (typeof bdir.entries === 'function') {
      const names: string[] = [];
      for await (const [entryName, entry] of bdir.entries()) {
        if (entry.kind === 'file' && entryName.startsWith('cabinet-') && entryName.endsWith('.json')) {
          names.push(entryName);
        }
      }
      names.sort().reverse();
      for (const oldName of names.slice(MAX_WEB_BACKUPS)) {
        try { await bdir.removeEntry(oldName); } catch { /* ignore */ }
      }
    }
  } catch { /* backup is best-effort */ }
}

async function writeCabinetToWebDir(dir: FsDirectoryHandle, raw: string, forceBackup = false): Promise<void> {
  const pretty = JSON.stringify(JSON.parse(raw), null, 2);
  await createWebCabinetBackup(dir, forceBackup ? 'pre-migrate' : 'auto', forceBackup);
  const fh = await dir.getFileHandle(CABINET_FILE, { create: true });
  const w = await fh.createWritable();
  await w.write(pretty);
  await w.close();
}

async function countWebBackups(dir: FsDirectoryHandle): Promise<number> {
  try {
    const bdir = await dir.getDirectoryHandle(BACKUP_DIR);
    if (typeof bdir.entries !== 'function') return 0;
    let n = 0;
    for await (const [name, entry] of bdir.entries()) {
      if (entry.kind === 'file' && name.startsWith('cabinet-') && name.endsWith('.json')) n++;
    }
    return n;
  } catch {
    return 0;
  }
}

function notifyStatus(): void {
  if (!callbacks?.onStatusChange) return;
  if (isTauriRuntime()) {
    callbacks.onStatusChange('disk', '核心资产已同步到本地数据目录（点击管理或迁移）');
    return;
  }
  if (webDirHandle && webDirGranted) {
    callbacks.onStatusChange('disk', `已绑定本地目录「${webDirHandle.name}」（自动写入 cabinet.json）`);
    return;
  }
  if (webDirHandle && !webDirGranted) {
    callbacks.onStatusChange('needs-auth', `点击恢复本地目录「${webDirHandle.name}」读写权限`);
    return;
  }
  callbacks.onStatusChange('browser', '当前暂存于浏览器，点击绑定本地数据目录');
}

// ---------------------------------------------------------------- Lifecycle & sync

export function scheduleCabinetDiskSave(raw: string): void {
  if (!readyForDiskWrite) return;
  if (!isTauriRuntime() && !(webDirHandle && webDirGranted)) return;
  queuedCabinetRaw = raw;
  writeChain = writeChain.then(async () => {
    const next = queuedCabinetRaw;
    if (next === null) return;
    queuedCabinetRaw = null;
    try {
      if (isTauriRuntime()) {
        const { invoke } = await import('@tauri-apps/api/core');
        await invoke('storage_write_cabinet', { content: next });
      } else if (webDirHandle && webDirGranted) {
        await writeCabinetToWebDir(webDirHandle, next);
      }
    } catch (err) {
      callbacks?.toast(`写入本地核心资产失败：${err instanceof Error ? err.message : String(err)}`, 'err');
    }
  });
}

export async function initAssetStorage(cb: StorageCallbacks): Promise<void> {
  callbacks = cb;
  readyForDiskWrite = false;
  try {
    if (isTauriRuntime()) {
      const { invoke } = await import('@tauri-apps/api/core');
      const diskRaw = await invoke<string | null>('storage_read_cabinet');
      if (diskRaw) {
        try {
          cb.applyCabinetJson(diskRaw);
        } catch (err) {
          cb.toast(`本地 cabinet.json 解析异常：${err instanceof Error ? err.message : String(err)}`, 'err');
        }
      } else {
        // First run on disk storage: migrate current cabinet (including any legacy WebView2 localStorage) to disk
        await invoke('storage_write_cabinet', { content: cb.getCabinetJson() });
      }
      readyForDiskWrite = true;
      notifyStatus();
      return;
    }

    // Web runtime: check if user previously bound a local data folder
    webDirHandle = await loadSavedWebDirHandle();
    if (webDirHandle) {
      const perm = typeof webDirHandle.queryPermission === 'function'
        ? await webDirHandle.queryPermission({ mode: 'readwrite' })
        : 'prompt';
      webDirGranted = perm === 'granted';
      if (webDirGranted) {
        const existing = await readCabinetFromWebDir(webDirHandle);
        if (existing) {
          try {
            cb.applyCabinetJson(existing.raw);
          } catch (err) {
            cb.toast(`读取本地目录 cabinet.json 失败：${err instanceof Error ? err.message : String(err)}`, 'err');
          }
        } else {
          await writeCabinetToWebDir(webDirHandle, cb.getCabinetJson());
        }
      }
    }
    readyForDiskWrite = true;
    notifyStatus();
  } catch (err) {
    readyForDiskWrite = true;
    notifyStatus();
    cb.toast(`初始化本地数据目录失败：${err instanceof Error ? err.message : String(err)}`, 'err');
  }
}

// ---------------------------------------------------------------- Storage Management Modal

function downloadJsonFile(name: string, text: string): void {
  const blob = new Blob([text], { type: 'application/json' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = name;
  a.click();
  URL.revokeObjectURL(url);
}

export async function openStorageSettingsModal(): Promise<void> {
  if (!callbacks) return;
  const cb = callbacks;

  document.getElementById('storage-settings-dialog')?.remove();
  const dlg = document.createElement('dialog');
  dlg.id = 'storage-settings-dialog';
  dlg.className = 'modal storage-modal';

  dlg.innerHTML = `
    <form method="dialog" class="modal-head">
      <h2>数据目录与存储管理</h2>
      <button class="icon" aria-label="关闭">×</button>
    </form>
    <div class="modal-body storage-body" id="st-body">
      <p class="storage-note">正在读取存储信息…</p>
    </div>
    <div class="modal-actions storage-footer">
      <div class="storage-footer-left">
        <button type="button" id="st-export-backup">导出完整备份 (.json)</button>
        <label class="storage-file-btn">
          导入备份恢复
          <input type="file" id="st-import-backup" accept=".json,application/json" hidden>
        </label>
      </div>
      <button type="button" id="st-close" class="primary">完成</button>
    </div>
  `;

  document.body.appendChild(dlg);
  dlg.showModal();

  const body = dlg.querySelector<HTMLElement>('#st-body')!;
  const closeBtn = dlg.querySelector<HTMLButtonElement>('#st-close')!;
  const exportBtn = dlg.querySelector<HTMLButtonElement>('#st-export-backup')!;
  const importInp = dlg.querySelector<HTMLInputElement>('#st-import-backup')!;

  closeBtn.addEventListener('click', () => dlg.close());
  dlg.addEventListener('close', () => dlg.remove());

  exportBtn.addEventListener('click', () => {
    const raw = JSON.stringify(JSON.parse(cb.getCabinetJson()), null, 2);
    const stamp = new Date().toISOString().slice(0, 10).replace(/-/g, '');
    downloadJsonFile(`spectra-cabinet-${stamp}.json`, raw);
    cb.toast('已导出完整胶卷库与胶片盒备份', 'ok');
  });

  importInp.addEventListener('change', async () => {
    const file = importInp.files?.[0];
    importInp.value = '';
    if (!file) return;
    try {
      const text = await file.text();
      cb.applyCabinetJson(text);
      scheduleCabinetDiskSave(cb.getCabinetJson());
      cb.toast(`已从 ${file.name} 恢复完整胶卷库与胶片盒`, 'ok');
      await renderBody();
    } catch (err) {
      cb.toast(`导入备份失败：${err instanceof Error ? err.message : String(err)}`, 'err');
    }
  });

  let pendingSwitchDir: TauriDirInspectResult | null = null;
  let pendingWebDir: { handle: FsDirectoryHandle; hasCabinet: boolean; cabinetBytes: number } | null = null;

  async function renderBody(): Promise<void> {
    if (isTauriRuntime()) {
      await renderTauriBody();
    } else {
      await renderWebBody();
    }
  }

  async function renderTauriBody(): Promise<void> {
    const { invoke } = await import('@tauri-apps/api/core');
    let info: TauriStorageInfo;
    try {
      info = await invoke<TauriStorageInfo>('storage_get_info');
    } catch (err) {
      body.innerHTML = `<p class="warn">读取数据目录状态失败：${escapeHtml(err instanceof Error ? err.message : String(err))}</p>`;
      return;
    }

    const pendingHtml = pendingSwitchDir
      ? `
        <div class="storage-confirm">
          <div class="storage-confirm-title">确认切换到目标目录</div>
          <div class="storage-path-box">${escapeHtml(pendingSwitchDir.path)}</div>
          <p class="storage-note">${
            pendingSwitchDir.hasCabinet
              ? `检测到该目录已存在 <code>cabinet.json</code>（${formatBytes(pendingSwitchDir.cabinetBytes)}，${pendingSwitchDir.galleryCount} 张索引照片）。请选择加载已有数据，或用当前数据迁移覆盖（旧文件会自动备份）。`
              : '该目录目前尚无 Spectra 资产文件。推荐将当前配方与缩略图缓存迁移过去，也可以作为空目录直接切换。'
          }</p>
          <div class="storage-btn-row">
            ${
              pendingSwitchDir.hasCabinet
                ? `<button type="button" class="primary" id="st-confirm-switch">直接加载该目录已有数据</button>
                   <button type="button" id="st-confirm-migrate">将当前数据迁移覆盖到该目录</button>`
                : `<button type="button" class="primary" id="st-confirm-migrate">迁移当前数据到该目录（推荐）</button>
                   <button type="button" id="st-confirm-switch">直接切换（不复制旧数据）</button>`
            }
            <button type="button" id="st-confirm-cancel">取消</button>
          </div>
        </div>
      `
      : '';

    body.innerHTML = `
      <div class="storage-section">
        <div class="storage-sec-head">
          <h3>核心资产数据目录</h3>
          <span class="storage-pill is-ok">${info.isCustom ? '自定义目录' : '系统默认通用目录'}</span>
        </div>
        <div class="storage-path-box" title="${escapeHtml(info.dataDir)}">${escapeHtml(info.dataDir)}</div>
        <p class="storage-note">
          胶卷配方与胶片盒自动以原子方式写入 <code>cabinet.json</code>，并保留最近 ${info.backupCount} 份滚动备份于 <code>backups/</code>。
          更改或迁移目录时原目录文件不会被删除，随时可安全回退。
        </p>
        <div class="storage-stats">
          <div><span>配方文件</span><b>${info.hasCabinet ? formatBytes(info.cabinetBytes) : '尚未写入'}</b></div>
          <div><span>最近保存</span><b>${escapeHtml(formatTime(info.cabinetUpdatedMs))}</b></div>
          <div><span>滚动备份</span><b>${info.backupCount} 份</b></div>
        </div>
        <div class="storage-btn-row">
          <button type="button" id="st-open-dir">打开数据目录</button>
          <button type="button" class="primary" id="st-change-dir">更改 / 迁移目录…</button>
          ${info.isCustom ? '<button type="button" id="st-reset-dir">恢复默认目录</button>' : ''}
        </div>
        ${info.isCustom ? `<p class="storage-sub">系统默认目录：<code>${escapeHtml(info.defaultDir)}</code></p>` : ''}
        ${pendingHtml}
      </div>

      <div class="storage-section">
        <div class="storage-sec-head">
          <h3>导入照片与 .ORF 索引</h3>
          <span class="storage-pill">仅路径 + 缩略图缓存</span>
        </div>
        <p class="storage-note">
          导入的 <code>.ORF</code> 与本地图片<strong>不会复制原文件</strong>，只在 <code>gallery-index.json</code> 记录原文件路径，
          并在 <code>cache/thumbnails/</code> 保留轻量 JPEG 缩略图；打开预览时直接按路径读取原图。
        </p>
        <div class="storage-stats">
          <div><span>已索引照片</span><b>${info.galleryCount} 张</b></div>
          <div><span>缺失原文件</span><b>${info.missingGalleryCount} 张</b></div>
          <div><span>缩略图缓存</span><b>${formatBytes(info.thumbCacheBytes)}</b></div>
        </div>
        <div class="storage-btn-row">
          <button type="button" id="st-clear-thumbs" ${info.thumbCacheBytes === 0 ? 'disabled' : ''}>清理缩略图缓存</button>
        </div>
      </div>
    `;

    body.querySelector('#st-open-dir')?.addEventListener('click', async () => {
      try {
        await invoke('open_in_explorer', { path: info.dataDir });
      } catch (err) {
        cb.toast(`无法打开目录：${err instanceof Error ? err.message : String(err)}`, 'err');
      }
    });

    body.querySelector('#st-change-dir')?.addEventListener('click', async () => {
      try {
        const picked = await invoke<string | null>('storage_pick_data_dir');
        if (!picked) return;
        const inspected = await invoke<TauriDirInspectResult>('storage_inspect_dir', { path: picked });
        if (!inspected.writable) {
          cb.toast(`所选目录不可写：${picked}`, 'err');
          return;
        }
        pendingSwitchDir = inspected;
        await renderBody();
      } catch (err) {
        cb.toast(`选择目录失败：${err instanceof Error ? err.message : String(err)}`, 'err');
      }
    });

    body.querySelector('#st-reset-dir')?.addEventListener('click', async () => {
      try {
        const inspected = await invoke<TauriDirInspectResult>('storage_inspect_dir', { path: info.defaultDir });
        pendingSwitchDir = inspected;
        await renderBody();
      } catch (err) {
        cb.toast(`检查默认目录失败：${err instanceof Error ? err.message : String(err)}`, 'err');
      }
    });

    const applyTauriSwitch = async (mode: 'migrate' | 'switch') => {
      if (!pendingSwitchDir) return;
      const targetPath = pendingSwitchDir.path;
      try {
        // Flush latest in-memory cabinet before migrating so nothing pending is missed
        if (mode === 'migrate') {
          await invoke('storage_write_cabinet', { content: cb.getCabinetJson() });
        }
        await invoke<TauriStorageInfo>('storage_change_data_dir', {
          newDir: targetPath,
          mode,
        });
        pendingSwitchDir = null;
        if (mode === 'switch') {
          const diskRaw = await invoke<string | null>('storage_read_cabinet');
          if (diskRaw) {
            cb.applyCabinetJson(diskRaw);
          } else {
            await invoke('storage_write_cabinet', { content: cb.getCabinetJson() });
          }
        }
        await cb.reloadGallery();
        notifyStatus();
        cb.toast(mode === 'migrate' ? '已迁移数据并切换目录' : '已切换到目标数据目录', 'ok');
        await renderBody();
      } catch (err) {
        cb.toast(`切换目录失败：${err instanceof Error ? err.message : String(err)}`, 'err');
      }
    };

    body.querySelector('#st-confirm-migrate')?.addEventListener('click', () => void applyTauriSwitch('migrate'));
    body.querySelector('#st-confirm-switch')?.addEventListener('click', () => void applyTauriSwitch('switch'));
    body.querySelector('#st-confirm-cancel')?.addEventListener('click', () => {
      pendingSwitchDir = null;
      void renderBody();
    });

    body.querySelector('#st-clear-thumbs')?.addEventListener('click', async () => {
      try {
        const res = await invoke<{ freedBytes: number; removedFiles: number }>('storage_clear_thumb_cache');
        await cb.reloadGallery();
        cb.toast(`已清理 ${res.removedFiles} 张缩略图缓存（释放 ${formatBytes(res.freedBytes)}）`, 'ok');
        await renderBody();
      } catch (err) {
        cb.toast(`清理缓存失败：${err instanceof Error ? err.message : String(err)}`, 'err');
      }
    });
  }

  async function renderWebBody(): Promise<void> {
    const canPickDir = supportsWebDirectoryPicker();
    const galleryStats = await getWebGalleryStats();
    let webCabInfo: { size: number; lastModified: number } | null = null;
    let webBackups = 0;
    if (webDirHandle && webDirGranted) {
      try {
        const c = await readCabinetFromWebDir(webDirHandle);
        if (c) webCabInfo = { size: c.size, lastModified: c.lastModified };
        webBackups = await countWebBackups(webDirHandle);
      } catch { /* ignore */ }
    }

    const statusBadge = webDirHandle
      ? webDirGranted
        ? `<span class="storage-pill is-ok">已同步本地目录</span>`
        : `<span class="storage-pill is-warn">待恢复读写授权</span>`
      : `<span class="storage-pill">浏览器暂存</span>`;

    const pendingHtml = pendingWebDir
      ? `
        <div class="storage-confirm">
          <div class="storage-confirm-title">确认绑定本地目录：${escapeHtml(pendingWebDir.handle.name)}</div>
          <p class="storage-note">${
            pendingWebDir.hasCabinet
              ? `该目录已包含 <code>cabinet.json</code>（${formatBytes(pendingWebDir.cabinetBytes)}），与 Spectra 桌面端格式完全通用。请选择直接加载，或将当前配方迁移覆盖过去（旧文件会自动备份）。`
              : '该目录尚无 <code>cabinet.json</code>，点击迁移将立即把当前全部胶卷与胶片盒写入该目录。'
          }</p>
          <div class="storage-btn-row">
            ${
              pendingWebDir.hasCabinet
                ? `<button type="button" class="primary" id="st-web-confirm-switch">直接加载该目录已有配方</button>
                   <button type="button" id="st-web-confirm-migrate">将当前配方迁移写入该目录</button>`
                : `<button type="button" class="primary" id="st-web-confirm-migrate">迁移当前配方到该目录（推荐）</button>`
            }
            <button type="button" id="st-web-confirm-cancel">取消</button>
          </div>
        </div>
      `
      : '';

    body.innerHTML = `
      <div class="storage-section">
        <div class="storage-sec-head">
          <h3>核心资产数据目录（网页端）</h3>
          ${statusBadge}
        </div>
        <div class="storage-path-box">${
          webDirHandle
            ? `已绑定文件夹：${escapeHtml(webDirHandle.name)}${webDirGranted ? '' : '（需重新点击授权恢复读写）'}`
            : '尚未绑定本地目录（当前暂存于当前浏览器域）'
        }</div>
        <p class="storage-note">
          网页版受浏览器安全沙箱限制，无法自动静默访问系统 <code>%APPDATA%\\Spectra</code>；
          绑定任意本地文件夹后，Spectra 会直接读写真实 <code>cabinet.json</code>（与桌面版通用软件目录格式 100% 互通，可自由迁移或网盘同步）。
        </p>
        ${
          webDirHandle && webDirGranted
            ? `<div class="storage-stats">
                <div><span>配方文件</span><b>${webCabInfo ? formatBytes(webCabInfo.size) : '即将写入'}</b></div>
                <div><span>最近保存</span><b>${escapeHtml(formatTime(webCabInfo?.lastModified))}</b></div>
                <div><span>滚动备份</span><b>${webBackups} 份</b></div>
              </div>`
            : ''
        }
        <div class="storage-btn-row">
          ${
            webDirHandle && !webDirGranted
              ? '<button type="button" class="primary" id="st-web-reauth">恢复读写授权</button>'
              : ''
          }
          ${
            canPickDir
              ? `<button type="button" class="${webDirHandle && !webDirGranted ? '' : 'primary'}" id="st-web-pick-dir">${
                  webDirHandle ? '更换 / 迁移目录…' : '绑定本地数据目录…'
                }</button>`
              : '<span class="storage-note">当前浏览器不支持本地目录绑定，推荐使用 Chrome / Edge 或 Spectra 桌面客户端。</span>'
          }
          ${webDirHandle ? '<button type="button" id="st-web-unbind">解除绑定</button>' : ''}
        </div>
        ${pendingHtml}
      </div>

      <div class="storage-section">
        <div class="storage-sec-head">
          <h3>导入照片与 .ORF 引用缓存</h3>
          <span class="storage-pill">仅句柄引用 + 缩略图</span>
        </div>
        <p class="storage-note">
          在 Chrome / Edge 中导入的 <code>.ORF</code> 仅保存轻量本地文件引用与 JPEG 缩略图，<strong>不再把 20MB 原文件复制到浏览器缓存</strong>。
        </p>
        <div class="storage-stats">
          <div><span>路径引用照片</span><b>${galleryStats.refCount} 张</b></div>
          <div><span>缩略图缓存</span><b>${formatBytes(galleryStats.thumbBytes)}</b></div>
          <div><span>旧版原图缓存</span><b>${galleryStats.legacyCount} 张（${formatBytes(galleryStats.legacyBytes)}）</b></div>
        </div>
        <div class="storage-btn-row">
          <button type="button" id="st-web-clear-thumbs" ${galleryStats.thumbBytes === 0 ? 'disabled' : ''}>清理缩略图缓存</button>
          ${
            galleryStats.legacyCount > 0
              ? `<button type="button" id="st-web-purge-legacy">清理旧版大图缓存（释放 ${formatBytes(galleryStats.legacyBytes)}）</button>`
              : ''
          }
        </div>
      </div>
    `;

    body.querySelector('#st-web-reauth')?.addEventListener('click', async () => {
      if (!webDirHandle || typeof webDirHandle.requestPermission !== 'function') return;
      try {
        const perm = await webDirHandle.requestPermission({ mode: 'readwrite' });
        if (perm !== 'granted') {
          cb.toast('未授予目录读写权限', 'err');
          return;
        }
        webDirGranted = true;
        const existing = await readCabinetFromWebDir(webDirHandle);
        if (existing) {
          cb.applyCabinetJson(existing.raw);
        } else {
          await writeCabinetToWebDir(webDirHandle, cb.getCabinetJson());
        }
        notifyStatus();
        cb.toast(`已恢复与「${webDirHandle.name}」的本地同步`, 'ok');
        await renderBody();
      } catch (err) {
        cb.toast(`恢复授权失败：${err instanceof Error ? err.message : String(err)}`, 'err');
      }
    });

    body.querySelector('#st-web-pick-dir')?.addEventListener('click', async () => {
      const picker = (
        window as unknown as {
          showDirectoryPicker?: (opts?: { id?: string; mode?: 'read' | 'readwrite' }) => Promise<FsDirectoryHandle>;
        }
      ).showDirectoryPicker;
      if (!picker) return;
      try {
        const picked = await picker({ id: 'spectra-data', mode: 'readwrite' });
        const existing = await readCabinetFromWebDir(picked);
        pendingWebDir = {
          handle: picked,
          hasCabinet: Boolean(existing),
          cabinetBytes: existing?.size ?? 0,
        };
        await renderBody();
      } catch (err) {
        if ((err as { name?: string })?.name === 'AbortError') return;
        cb.toast(`选择目录失败：${err instanceof Error ? err.message : String(err)}`, 'err');
      }
    });

    const applyWebBind = async (mode: 'migrate' | 'switch') => {
      if (!pendingWebDir) return;
      const target = pendingWebDir.handle;
      try {
        if (mode === 'migrate') {
          await writeCabinetToWebDir(target, cb.getCabinetJson(), true);
        } else {
          const existing = await readCabinetFromWebDir(target);
          if (existing) cb.applyCabinetJson(existing.raw);
        }
        webDirHandle = target;
        webDirGranted = true;
        await saveWebDirHandle(target);
        pendingWebDir = null;
        notifyStatus();
        cb.toast(
          mode === 'migrate'
            ? `已迁移核心资产并绑定目录「${target.name}」`
            : `已加载并绑定目录「${target.name}」`,
          'ok',
        );
        await renderBody();
      } catch (err) {
        cb.toast(`绑定目录失败：${err instanceof Error ? err.message : String(err)}`, 'err');
      }
    };

    body.querySelector('#st-web-confirm-migrate')?.addEventListener('click', () => void applyWebBind('migrate'));
    body.querySelector('#st-web-confirm-switch')?.addEventListener('click', () => void applyWebBind('switch'));
    body.querySelector('#st-web-confirm-cancel')?.addEventListener('click', () => {
      pendingWebDir = null;
      void renderBody();
    });

    body.querySelector('#st-web-unbind')?.addEventListener('click', async () => {
      webDirHandle = null;
      webDirGranted = false;
      pendingWebDir = null;
      await saveWebDirHandle(null);
      notifyStatus();
      cb.toast('已解除本地目录绑定（本地文件保留不受影响）', 'ok');
      await renderBody();
    });

    body.querySelector('#st-web-clear-thumbs')?.addEventListener('click', async () => {
      const res = await clearWebThumbCache();
      await cb.reloadGallery();
      cb.toast(`已清理 ${res.cleared} 张缩略图缓存（释放 ${formatBytes(res.freedBytes)}）`, 'ok');
      await renderBody();
    });

    body.querySelector('#st-web-purge-legacy')?.addEventListener('click', async () => {
      const res = await purgeLegacyGalleryBlobs();
      await cb.reloadGallery();
      cb.toast(`已清理 ${res.removed} 项旧版浏览器大图缓存（释放 ${formatBytes(res.freedBytes)}）`, 'ok');
      await renderBody();
    });
  }

  await renderBody();
}
