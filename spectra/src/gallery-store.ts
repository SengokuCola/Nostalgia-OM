import { storageName } from './storage-name';
import { isTauriRuntime } from './installer-modal';

export type StoredPhotoSource = 'tauri-path' | 'web-handle' | 'legacy-blob' | 'session';

export interface FsFileHandle {
  readonly kind: 'file';
  readonly name: string;
  getFile(): Promise<File>;
  queryPermission?(desc?: { mode?: 'read' | 'readwrite' }): Promise<'granted' | 'denied' | 'prompt'>;
  requestPermission?(desc?: { mode?: 'read' | 'readwrite' }): Promise<'granted' | 'denied' | 'prompt'>;
}

export interface LocalFileMeta {
  path: string;
  name: string;
  exists: boolean;
  size: number;
  mtimeMs: number;
}

export interface StoredPhoto {
  id: string;
  source: StoredPhotoSource;
  name: string;
  isOrf: boolean;
  path?: string;
  handle?: FsFileHandle;
  refKey?: number;
  legacyKey?: number;
  legacyFile?: File;
  exists: boolean;
  thumbnail?: string;
  rawThumbnailRevision?: number;
  size?: number;
  mtimeMs?: number;
  addedAt?: number;
}

export interface NewWebHandlePhoto {
  name: string;
  isOrf: boolean;
  handle: FsFileHandle;
  thumbnail?: string;
  rawThumbnailRevision?: number;
  size?: number;
  mtimeMs?: number;
}

export interface NewTauriPathPhoto {
  path: string;
  name: string;
  isOrf: boolean;
  thumbnail?: string;
  rawThumbnailRevision?: number;
}

export interface GallerySnapshot {
  imports: StoredPhoto[];
  hidden: Set<string>;
}

export interface WebGalleryStats {
  refCount: number;
  thumbBytes: number;
  legacyCount: number;
  legacyBytes: number;
}

export class PhotoMissingError extends Error {
  readonly photoPath?: string;
  constructor(message: string, photoPath?: string) {
    super(message);
    this.name = 'PhotoMissingError';
    this.photoPath = photoPath;
  }
}

export class PhotoPermissionError extends Error {
  constructor(message = '需要点击授权以读取本地原文件') {
    super(message);
    this.name = 'PhotoPermissionError';
  }
}

// ---------------------------------------------------------------- Tauri IPC helpers

interface TauriGalleryItemPayload {
  id: string;
  path: string;
  name: string;
  isOrf: boolean;
  exists: boolean;
  thumbnail?: string | null;
  rawThumbnailRevision?: number | null;
  size?: number | null;
  mtimeMs?: number | null;
  addedAt: number;
}

interface TauriGalleryPayload {
  items: TauriGalleryItemPayload[];
  hidden: string[];
}

function toChunkBytes(part: unknown): Uint8Array<ArrayBuffer> | null {
  if (part instanceof ArrayBuffer) return new Uint8Array(part);
  if (ArrayBuffer.isView(part)) {
    const out = new Uint8Array(part.byteLength);
    out.set(new Uint8Array(part.buffer, part.byteOffset, part.byteLength));
    return out;
  }
  if (Array.isArray(part)) return new Uint8Array(part);
  return null;
}

function mapTauriItem(it: TauriGalleryItemPayload): StoredPhoto {
  return {
    id: it.id,
    source: 'tauri-path',
    name: it.name,
    isOrf: it.isOrf,
    path: it.path,
    exists: it.exists,
    thumbnail: it.thumbnail ?? undefined,
    rawThumbnailRevision: it.rawThumbnailRevision ?? undefined,
    size: it.size ?? undefined,
    mtimeMs: it.mtimeMs ?? undefined,
    addedAt: it.addedAt,
  };
}

function guessMime(name: string): string {
  const lower = name.toLowerCase();
  if (lower.endsWith('.orf')) return 'image/x-olympus-orf';
  if (lower.endsWith('.png')) return 'image/png';
  if (lower.endsWith('.webp')) return 'image/webp';
  return 'image/jpeg';
}

export interface OrfEmbeddedThumb {
  dataUrl: string;
  orientation: number;
}

export async function readTauriOrfThumb(path: string): Promise<OrfEmbeddedThumb | null> {
  const { invoke } = await import('@tauri-apps/api/core');
  return invoke<OrfEmbeddedThumb | null>('read_local_orf_thumb', { path });
}

export async function readTauriLocalFile(
  path: string,
  name: string,
  expectedSize?: number,
  onProgress?: (loaded: number, total: number) => void,
): Promise<File> {
  const { invoke } = await import('@tauri-apps/api/core');
  const CHUNK = 2 * 1024 * 1024;
  const MAX_BYTES = 256 * 1024 * 1024;
  const chunks: Uint8Array<ArrayBuffer>[] = [];
  let loaded = 0;
  try {
    for (let offset = 0; offset < MAX_BYTES; offset += CHUNK) {
      const raw = await invoke<unknown>('read_local_file', { path, offset, length: CHUNK });
      const part = toChunkBytes(raw);
      if (!part || part.byteLength === 0) break;
      chunks.push(part);
      loaded += part.byteLength;
      onProgress?.(loaded, expectedSize && expectedSize > loaded ? expectedSize : loaded);
      if (part.byteLength < CHUNK) break;
    }
  } catch (err) {
    const msg = err instanceof Error ? err.message : String(err);
    if (/找不到|No such file|not found|系统找不到|无法打开原文件/i.test(msg)) {
      throw new PhotoMissingError(`找不到原文件：${path}`, path);
    }
    throw new Error(msg);
  }
  if (!chunks.length) {
    throw new PhotoMissingError(`原文件为空或不可读：${path}`, path);
  }
  return new File(chunks, name, { type: guessMime(name) });
}

export async function pickTauriPhotoFiles(): Promise<LocalFileMeta[]> {
  const { invoke } = await import('@tauri-apps/api/core');
  return invoke<LocalFileMeta[]>('pick_photo_files');
}

export async function pickTauriSinglePhotoFile(title?: string): Promise<LocalFileMeta | null> {
  const { invoke } = await import('@tauri-apps/api/core');
  return invoke<LocalFileMeta | null>('pick_single_photo_file', { title: title ?? null });
}

// ---------------------------------------------------------------- Web IndexedDB (handles + thumbnails only)

const REFS_DB_NAME = 'spectra.gallery.refs.v1';
const REFS_DB_VERSION = 1;
const LEGACY_DB_NAME = 'caduceus.om3.preview-gallery';

interface WebRefRecord {
  key?: number;
  name: string;
  isOrf: boolean;
  handle: FsFileHandle;
  thumbnail?: string;
  rawThumbnailRevision?: number;
  size?: number;
  mtimeMs?: number;
  addedAt: number;
}

interface LegacyRecord {
  key: number;
  file: File;
  thumbnail: string;
  rawThumbnailRevision?: number;
}

let refsConn: Promise<IDBDatabase> | undefined;
function refsDatabase(): Promise<IDBDatabase> {
  return (refsConn ??= storageName(REFS_DB_NAME).then(name => new Promise<IDBDatabase>((resolve, reject) => {
    const request = indexedDB.open(name, REFS_DB_VERSION);
    request.onupgradeneeded = () => {
      const db = request.result;
      if (!db.objectStoreNames.contains('refs')) {
        db.createObjectStore('refs', { keyPath: 'key', autoIncrement: true });
      }
      if (!db.objectStoreNames.contains('hidden')) {
        db.createObjectStore('hidden');
      }
    };
    request.onsuccess = () => {
      const db = request.result;
      db.onversionchange = () => {
        db.close();
        refsConn = undefined;
      };
      resolve(db);
    };
    request.onerror = () => reject(request.error);
  })).catch((error) => {
    refsConn = undefined;
    throw error;
  }));
}

function committed(tx: IDBTransaction): Promise<void> {
  return new Promise<void>((resolve, reject) => {
    tx.oncomplete = () => resolve();
    tx.onabort = () => reject(tx.error);
    tx.onerror = () => reject(tx.error);
  });
}

async function openLegacyDatabaseIfExists(): Promise<IDBDatabase | null> {
  if (typeof indexedDB === 'undefined') return null;
  if (typeof indexedDB.databases === 'function') {
    try {
      const list = await indexedDB.databases();
      if (!list.some((d) => d.name === LEGACY_DB_NAME)) return null;
    } catch {
      // Fall through to open check
    }
  }
  return new Promise<IDBDatabase | null>((resolve) => {
    let created = false;
    const req = indexedDB.open(LEGACY_DB_NAME, 1);
    req.onupgradeneeded = () => {
      created = true;
      req.transaction?.abort();
    };
    req.onsuccess = () => {
      if (created) {
        req.result.close();
        resolve(null);
      } else {
        resolve(req.result);
      }
    };
    req.onerror = () => resolve(null);
  });
}

async function loadLegacyGallery(): Promise<{ imports: StoredPhoto[]; hidden: string[] }> {
  const db = await openLegacyDatabaseIfExists();
  if (!db) return { imports: [], hidden: [] };
  try {
    const hasImports = db.objectStoreNames.contains('imports');
    const hasHidden = db.objectStoreNames.contains('hidden');
    if (!hasImports && !hasHidden) return { imports: [], hidden: [] };
    const stores = [...(hasImports ? ['imports'] : []), ...(hasHidden ? ['hidden'] : [])];
    const tx = db.transaction(stores, 'readonly');
    const impReq = hasImports ? tx.objectStore('imports').getAll() : null;
    const hidReq = hasHidden ? tx.objectStore('hidden').getAllKeys() : null;
    await committed(tx);
    const records = (impReq?.result ?? []) as LegacyRecord[];
    const imports: StoredPhoto[] = records
      .filter((r) => r && r.file)
      .map((r) => ({
        id: `legacy-${r.key}`,
        source: 'legacy-blob',
        name: r.file.name,
        isOrf: /\.orf$/i.test(r.file.name),
        legacyKey: r.key,
        legacyFile: r.file,
        exists: true,
        thumbnail: r.thumbnail,
        rawThumbnailRevision: r.rawThumbnailRevision,
        size: r.file.size,
      }));
    const hidden = ((hidReq?.result ?? []) as unknown[]).map((k) => String(k));
    return { imports, hidden };
  } catch {
    return { imports: [], hidden: [] };
  } finally {
    db.close();
  }
}

export function supportsWebFilePicker(): boolean {
  return (
    typeof window !== 'undefined' &&
    typeof (window as unknown as { showOpenFilePicker?: unknown }).showOpenFilePicker === 'function'
  );
}

export async function pickWebPhotoHandles(multiple = true): Promise<FsFileHandle[]> {
  const picker = (
    window as unknown as {
      showOpenFilePicker?: (opts?: {
        multiple?: boolean;
        excludeAcceptAllOption?: boolean;
        types?: { description?: string; accept: Record<string, string[]> }[];
      }) => Promise<FsFileHandle[]>;
    }
  ).showOpenFilePicker;
  if (!picker) return [];
  try {
    return await picker({
      multiple,
      types: [
        {
          description: '照片与 OM-3 RAW 文件（仅记录本地引用）',
          accept: {
            'image/*': ['.jpg', '.jpeg', '.png', '.webp', '.bmp'],
            'application/octet-stream': ['.orf', '.ORF'],
          },
        },
      ],
    });
  } catch (err) {
    if ((err as { name?: string })?.name === 'AbortError') return [];
    throw err;
  }
}

// ---------------------------------------------------------------- Unified gallery API

export async function loadGallery(): Promise<GallerySnapshot> {
  if (isTauriRuntime()) {
    const { invoke } = await import('@tauri-apps/api/core');
    const payload = await invoke<TauriGalleryPayload>('storage_read_gallery');
    return {
      imports: payload.items.map(mapTauriItem),
      hidden: new Set(payload.hidden),
    };
  }

  const db = await refsDatabase();
  const tx = db.transaction(['refs', 'hidden'], 'readonly');
  const refsReq = tx.objectStore('refs').getAll();
  const hiddenReq = tx.objectStore('hidden').getAllKeys();
  await committed(tx);

  const refs = (refsReq.result as WebRefRecord[]).map<StoredPhoto>((rec) => ({
    id: `ref-${rec.key}`,
    source: 'web-handle',
    name: rec.name,
    isOrf: rec.isOrf,
    handle: rec.handle,
    refKey: rec.key,
    exists: true,
    thumbnail: rec.thumbnail,
    rawThumbnailRevision: rec.rawThumbnailRevision,
    size: rec.size,
    mtimeMs: rec.mtimeMs,
    addedAt: rec.addedAt,
  }));

  const hidden = new Set<string>((hiddenReq.result as unknown[]).map((k) => String(k)));
  const legacy = await loadLegacyGallery();
  for (const h of legacy.hidden) hidden.add(h);

  return {
    imports: [...legacy.imports, ...refs],
    hidden,
  };
}

export async function storeTauriPhotoRefs(items: NewTauriPathPhoto[]): Promise<StoredPhoto[]> {
  const { invoke } = await import('@tauri-apps/api/core');
  const saved = await invoke<TauriGalleryItemPayload[]>('storage_add_gallery_items', { items });
  return saved.map(mapTauriItem);
}

export async function storeWebHandleRefs(items: NewWebHandlePhoto[]): Promise<StoredPhoto[]> {
  const db = await refsDatabase();
  const tx = db.transaction('refs', 'readwrite');
  const store = tx.objectStore('refs');
  const now = Date.now();
  const requests = items.map((item) => {
    const rec: WebRefRecord = {
      name: item.name,
      isOrf: item.isOrf,
      handle: item.handle,
      thumbnail: item.thumbnail,
      rawThumbnailRevision: item.rawThumbnailRevision,
      size: item.size,
      mtimeMs: item.mtimeMs,
      addedAt: now,
    };
    return { rec, req: store.add(rec) };
  });
  await committed(tx);
  return requests.map(({ rec, req }) => {
    const key = Number(req.result);
    return {
      id: `ref-${key}`,
      source: 'web-handle',
      name: rec.name,
      isOrf: rec.isOrf,
      handle: rec.handle,
      refKey: key,
      exists: true,
      thumbnail: rec.thumbnail,
      rawThumbnailRevision: rec.rawThumbnailRevision,
      size: rec.size,
      mtimeMs: rec.mtimeMs,
      addedAt: rec.addedAt,
    };
  });
}

export async function refreshPhotoThumbnail(
  photo: StoredPhoto,
  thumbnail: string,
  revision?: number,
): Promise<void> {
  if (photo.source === 'tauri-path' && isTauriRuntime()) {
    const { invoke } = await import('@tauri-apps/api/core');
    await invoke('storage_update_gallery_thumb', {
      id: photo.id,
      thumbnail,
      revision: revision ?? null,
    });
    return;
  }

  if (photo.source === 'web-handle' && photo.refKey !== undefined) {
    const db = await refsDatabase();
    const tx = db.transaction('refs', 'readwrite');
    const store = tx.objectStore('refs');
    const read = store.get(photo.refKey);
    read.onsuccess = () => {
      const rec = read.result as WebRefRecord | undefined;
      if (!rec) return;
      if (revision === undefined || (rec.rawThumbnailRevision ?? 0) < revision || !rec.thumbnail) {
        store.put({
          ...rec,
          thumbnail,
          ...(revision !== undefined ? { rawThumbnailRevision: revision } : {}),
        });
      }
    };
    await committed(tx);
    return;
  }

  if (photo.source === 'legacy-blob' && photo.legacyKey !== undefined) {
    const db = await openLegacyDatabaseIfExists();
    if (!db) return;
    try {
      const tx = db.transaction('imports', 'readwrite');
      const store = tx.objectStore('imports');
      const read = store.get(photo.legacyKey);
      read.onsuccess = () => {
        const rec = read.result as LegacyRecord | undefined;
        if (rec && (revision === undefined || (rec.rawThumbnailRevision ?? 0) < revision)) {
          store.put({
            ...rec,
            thumbnail,
            ...(revision !== undefined ? { rawThumbnailRevision: revision } : {}),
          });
        }
      };
      await committed(tx);
    } finally {
      db.close();
    }
  }
}

export async function storeRemoval(photoId: string, stored?: StoredPhoto): Promise<void> {
  if (isTauriRuntime()) {
    const { invoke } = await import('@tauri-apps/api/core');
    await invoke('storage_remove_gallery_item', {
      id: photoId,
      isBuiltin: !stored,
    });
    return;
  }

  if (!stored) {
    const db = await refsDatabase();
    const tx = db.transaction('hidden', 'readwrite');
    tx.objectStore('hidden').put(true, photoId);
    await committed(tx);
    return;
  }

  if (stored.source === 'web-handle' && stored.refKey !== undefined) {
    const db = await refsDatabase();
    const tx = db.transaction('refs', 'readwrite');
    tx.objectStore('refs').delete(stored.refKey);
    await committed(tx);
    return;
  }

  if (stored.source === 'legacy-blob' && stored.legacyKey !== undefined) {
    const db = await openLegacyDatabaseIfExists();
    if (!db) return;
    try {
      const tx = db.transaction('imports', 'readwrite');
      tx.objectStore('imports').delete(stored.legacyKey);
      await committed(tx);
    } finally {
      db.close();
    }
  }
}

export async function resolvePhotoFile(
  photo: StoredPhoto,
  options: { allowPrompt?: boolean; onProgress?: (loaded: number, total: number) => void } = {},
): Promise<File> {
  if (photo.source === 'tauri-path') {
    if (!photo.path) throw new PhotoMissingError('缺少原文件路径');
    return readTauriLocalFile(photo.path, photo.name, photo.size, options.onProgress);
  }

  if (photo.source === 'web-handle') {
    const handle = photo.handle;
    if (!handle) throw new PhotoMissingError('缺少本地文件句柄');
    if (typeof handle.queryPermission === 'function') {
      const perm = await handle.queryPermission({ mode: 'read' });
      if (perm !== 'granted') {
        if (!options.allowPrompt || typeof handle.requestPermission !== 'function') {
          throw new PhotoPermissionError(`点击以重新授权读取本地原文件：${photo.name}`);
        }
        const granted = await handle.requestPermission({ mode: 'read' });
        if (granted !== 'granted') {
          throw new PhotoPermissionError(`未授予读取权限：${photo.name}`);
        }
      }
    }
    try {
      return await handle.getFile();
    } catch (err) {
      const name = (err as { name?: string })?.name;
      if (name === 'NotFoundError') {
        throw new PhotoMissingError(`原文件已移动或删除：${photo.name}`);
      }
      if (name === 'NotAllowedError' || name === 'SecurityError') {
        throw new PhotoPermissionError(`需要授权以读取本地原文件：${photo.name}`);
      }
      throw err;
    }
  }

  if (photo.legacyFile) return photo.legacyFile;
  throw new PhotoMissingError(`无法读取照片：${photo.name}`);
}

export async function relocateStoredPhoto(photo: StoredPhoto): Promise<StoredPhoto | null> {
  if (photo.source === 'tauri-path' && isTauriRuntime()) {
    const picked = await pickTauriSinglePhotoFile(`重新定位原文件（${photo.name}）`);
    if (!picked) return null;
    const { invoke } = await import('@tauri-apps/api/core');
    const updated = await invoke<TauriGalleryItemPayload>('storage_relocate_gallery_item', {
      id: photo.id,
      newPath: picked.path,
    });
    return mapTauriItem(updated);
  }

  if (photo.source === 'web-handle' && photo.refKey !== undefined && supportsWebFilePicker()) {
    const handles = await pickWebPhotoHandles(false);
    const handle = handles[0];
    if (!handle) return null;
    const file = await handle.getFile();
    const isOrf = /\.orf$/i.test(file.name);
    const db = await refsDatabase();
    const tx = db.transaction('refs', 'readwrite');
    const store = tx.objectStore('refs');
    const read = store.get(photo.refKey);
    read.onsuccess = () => {
      const rec = read.result as WebRefRecord | undefined;
      if (!rec) return;
      store.put({
        ...rec,
        name: file.name,
        isOrf,
        handle,
        size: file.size,
        mtimeMs: file.lastModified,
      });
    };
    await committed(tx);
    return {
      ...photo,
      name: file.name,
      isOrf,
      handle,
      exists: true,
      size: file.size,
      mtimeMs: file.lastModified,
    };
  }

  return null;
}

export async function getWebGalleryStats(): Promise<WebGalleryStats> {
  if (typeof indexedDB === 'undefined') {
    return { refCount: 0, thumbBytes: 0, legacyCount: 0, legacyBytes: 0 };
  }
  let refCount = 0;
  let thumbBytes = 0;
  try {
    const db = await refsDatabase();
    const tx = db.transaction('refs', 'readonly');
    const req = tx.objectStore('refs').getAll();
    await committed(tx);
    const recs = req.result as WebRefRecord[];
    refCount = recs.length;
    for (const r of recs) {
      if (r.thumbnail) thumbBytes += r.thumbnail.length;
    }
  } catch { /* ignore */ }

  let legacyCount = 0;
  let legacyBytes = 0;
  const legacy = await loadLegacyGallery();
  legacyCount = legacy.imports.length;
  for (const item of legacy.imports) {
    legacyBytes += (item.legacyFile?.size ?? 0) + (item.thumbnail?.length ?? 0);
  }

  return { refCount, thumbBytes, legacyCount, legacyBytes };
}

export async function clearWebThumbCache(): Promise<{ cleared: number; freedBytes: number }> {
  const db = await refsDatabase();
  const tx = db.transaction('refs', 'readwrite');
  const store = tx.objectStore('refs');
  const req = store.getAll();
  let cleared = 0;
  let freedBytes = 0;
  req.onsuccess = () => {
    const recs = req.result as WebRefRecord[];
    for (const rec of recs) {
      if (rec.thumbnail) {
        freedBytes += rec.thumbnail.length;
        cleared++;
        store.put({
          ...rec,
          thumbnail: undefined,
          ...(rec.isOrf ? { rawThumbnailRevision: 0 } : {}),
        });
      }
    }
  };
  await committed(tx);
  return { cleared, freedBytes };
}

export async function purgeLegacyGalleryBlobs(): Promise<{ removed: number; freedBytes: number }> {
  const db = await openLegacyDatabaseIfExists();
  if (!db) return { removed: 0, freedBytes: 0 };
  let removed = 0;
  let freedBytes = 0;
  try {
    if (db.objectStoreNames.contains('imports')) {
      const tx = db.transaction('imports', 'readwrite');
      const store = tx.objectStore('imports');
      const req = store.getAll();
      req.onsuccess = () => {
        const recs = req.result as LegacyRecord[];
        removed = recs.length;
        for (const r of recs) {
          freedBytes += (r.file?.size ?? 0) + (r.thumbnail?.length ?? 0);
        }
        store.clear();
      };
      await committed(tx);
    }
  } finally {
    db.close();
  }
  return { removed, freedBytes };
}
