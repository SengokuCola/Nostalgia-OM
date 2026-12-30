use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::collections::HashSet;
use std::fs::{self, File};
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};
use std::sync::{Mutex, OnceLock};
use std::time::{SystemTime, UNIX_EPOCH};
use tauri::ipc::Response as IpcResponse;
use tauri::{AppHandle, Manager};
use tauri_plugin_dialog::DialogExt;

const CONFIG_FILE_NAME: &str = "storage-config.json";
const CABINET_FILE_NAME: &str = "cabinet.json";
const GALLERY_INDEX_FILE_NAME: &str = "gallery-index.json";
const GALLERY_SCHEMA: &str = "spectra-gallery/1";
const BACKUP_DIR_NAME: &str = "backups";
const THUMB_CACHE_REL: &[&str] = &["cache", "thumbnails"];
const MAX_BACKUPS: usize = 5;
const BACKUP_INTERVAL_SECS: u64 = 300;

static LAST_BACKUP_SECS: OnceLock<Mutex<u64>> = OnceLock::new();
static ALLOWED_PHOTO_PATHS: OnceLock<Mutex<HashSet<String>>> = OnceLock::new();

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
#[serde(rename_all = "camelCase")]
struct StorageConfig {
    custom_data_dir: Option<String>,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct StorageInfo {
    pub data_dir: String,
    pub default_dir: String,
    pub is_custom: bool,
    pub has_cabinet: bool,
    pub cabinet_bytes: u64,
    pub cabinet_updated_ms: Option<u64>,
    pub backup_count: usize,
    pub gallery_count: usize,
    pub missing_gallery_count: usize,
    pub thumb_cache_bytes: u64,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct DirInspectResult {
    pub path: String,
    pub exists: bool,
    pub writable: bool,
    pub has_cabinet: bool,
    pub cabinet_bytes: u64,
    pub gallery_count: usize,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct GalleryIndexFile {
    #[serde(default = "default_gallery_schema")]
    pub schema: String,
    #[serde(default)]
    pub hidden: Vec<String>,
    #[serde(default)]
    pub items: Vec<GalleryIndexEntry>,
}

fn default_gallery_schema() -> String {
    GALLERY_SCHEMA.to_string()
}

impl Default for GalleryIndexFile {
    fn default() -> Self {
        Self {
            schema: default_gallery_schema(),
            hidden: Vec::new(),
            items: Vec::new(),
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct GalleryIndexEntry {
    pub id: String,
    pub path: String,
    pub name: String,
    pub is_orf: bool,
    #[serde(default)]
    pub thumbnail_file: Option<String>,
    #[serde(default)]
    pub raw_thumbnail_revision: Option<u32>,
    #[serde(default)]
    pub size: Option<u64>,
    #[serde(default)]
    pub mtime_ms: Option<u64>,
    #[serde(default)]
    pub added_at: u64,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct GalleryItemPayload {
    pub id: String,
    pub path: String,
    pub name: String,
    pub is_orf: bool,
    pub exists: bool,
    pub thumbnail: Option<String>,
    pub raw_thumbnail_revision: Option<u32>,
    pub size: Option<u64>,
    pub mtime_ms: Option<u64>,
    pub added_at: u64,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct GalleryPayload {
    pub items: Vec<GalleryItemPayload>,
    pub hidden: Vec<String>,
}

#[derive(Debug, Clone, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct NewGalleryItemInput {
    pub path: String,
    pub name: String,
    pub is_orf: bool,
    pub thumbnail: Option<String>,
    pub raw_thumbnail_revision: Option<u32>,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct LocalFileMeta {
    pub path: String,
    pub name: String,
    pub exists: bool,
    pub size: u64,
    pub mtime_ms: u64,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct OrfEmbeddedThumb {
    pub data_url: String,
    pub orientation: u16,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct CacheClearResult {
    pub freed_bytes: u64,
    pub removed_files: usize,
}

fn now_secs() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0)
}

fn now_ms() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_millis() as u64)
        .unwrap_or(0)
}

fn mtime_ms(meta: &fs::Metadata) -> Option<u64> {
    meta.modified()
        .ok()
        .and_then(|t| t.duration_since(UNIX_EPOCH).ok())
        .map(|d| d.as_millis() as u64)
}

fn normalize_path_key(path: &Path) -> String {
    let canonical = fs::canonicalize(path).unwrap_or_else(|_| path.to_path_buf());
    let s = canonical.to_string_lossy().to_string();
    #[cfg(windows)]
    {
        let stripped = s.strip_prefix(r"\\?\").unwrap_or(&s);
        stripped.replace('/', "\\").to_ascii_lowercase()
    }
    #[cfg(not(windows))]
    {
        s
    }
}

fn same_dir(a: &Path, b: &Path) -> bool {
    normalize_path_key(a) == normalize_path_key(b)
}

fn allow_photo_path(path: &Path) {
    let key = normalize_path_key(path);
    let set = ALLOWED_PHOTO_PATHS.get_or_init(|| Mutex::new(HashSet::new()));
    if let Ok(mut guard) = set.lock() {
        guard.insert(key);
    }
}

fn is_allowed_photo_path(app: &AppHandle, path: &Path) -> bool {
    let key = normalize_path_key(path);
    let set = ALLOWED_PHOTO_PATHS.get_or_init(|| Mutex::new(HashSet::new()));
    if let Ok(guard) = set.lock() {
        if guard.contains(&key) {
            return true;
        }
    }
    // Refresh from current gallery index in case paths were loaded from another session or migrated dir
    if let Ok((data_dir, _, _)) = resolve_data_dir(app) {
        let index = read_gallery_index(&data_dir);
        if let Ok(mut guard) = set.lock() {
            for item in &index.items {
                guard.insert(normalize_path_key(Path::new(&item.path)));
            }
            if guard.contains(&key) {
                return true;
            }
        }
    }
    false
}

/// Default standard OS application data directory:
/// - Windows: %APPDATA%\Spectra
/// - macOS: ~/Library/Application Support/Spectra
/// - Linux: ~/.local/share/Spectra
/// Automatically migrates any existing legacy LookLab folder on first launch.
pub fn default_data_dir(app: &AppHandle) -> Result<PathBuf, String> {
    let parent_dir = app.path().data_dir().ok();
    let base = parent_dir
        .as_ref()
        .map(|d| d.join("Spectra"))
        .or_else(|| app.path().app_data_dir().ok())
        .ok_or_else(|| "无法获取系统应用数据目录".to_string())?;
    fs::create_dir_all(&base).map_err(|e| format!("无法创建默认数据目录：{}（{e}）", base.display()))?;

    if let Some(parent) = parent_dir {
        import_previous_data(&parent, &base)?;
    }
    Ok(base)
}

const PREVIOUS_APP: &str = "AmberRoom";

fn import_previous_data(parent: &Path, base: &Path) -> Result<(), String> {
    let has_data = |dir: &Path| {
        [CABINET_FILE_NAME, CONFIG_FILE_NAME, GALLERY_INDEX_FILE_NAME]
            .iter()
            .any(|name| dir.join(name).is_file())
    };
    if has_data(base) {
        return Ok(());
    }
    for previous in [PREVIOUS_APP, "LookLab"] {
        let source = parent.join(previous);
        if has_data(&source) && !same_dir(&source, base) {
            migrate_data_contents(&source, base)?;
            if config_path(&source).is_file() {
                fs::copy(config_path(&source), config_path(base))
                    .map_err(|e| format!("迁移旧版存储配置失败：{e}"))?;
            }
            break;
        }
    }
    Ok(())
}

fn config_path(default_dir: &Path) -> PathBuf {
    default_dir.join(CONFIG_FILE_NAME)
}

fn read_storage_config(default_dir: &Path) -> StorageConfig {
    let path = config_path(default_dir);
    let Ok(raw) = fs::read_to_string(&path) else {
        return StorageConfig::default();
    };
    serde_json::from_str(&raw).unwrap_or_default()
}

fn write_storage_config(default_dir: &Path, cfg: &StorageConfig) -> Result<(), String> {
    let json = serde_json::to_string_pretty(cfg)
        .map_err(|e| format!("序列化存储配置失败：{e}"))?;
    atomic_write(&config_path(default_dir), json.as_bytes())
}

pub fn resolve_data_dir(app: &AppHandle) -> Result<(PathBuf, PathBuf, bool), String> {
    let default_dir = default_data_dir(app)?;
    let cfg = read_storage_config(&default_dir);
    if let Some(custom) = cfg.custom_data_dir.as_deref().map(str::trim).filter(|s| !s.is_empty()) {
        let custom_path = PathBuf::from(custom);
        if !same_dir(&custom_path, &default_dir) {
            let _ = fs::create_dir_all(&custom_path);
            return Ok((custom_path, default_dir, true));
        }
    }
    Ok((default_dir.clone(), default_dir, false))
}

fn thumbs_dir(data_dir: &Path) -> PathBuf {
    let mut p = data_dir.to_path_buf();
    for seg in THUMB_CACHE_REL {
        p.push(seg);
    }
    p
}

fn backups_dir(data_dir: &Path) -> PathBuf {
    data_dir.join(BACKUP_DIR_NAME)
}

fn atomic_write(path: &Path, bytes: &[u8]) -> Result<(), String> {
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent)
            .map_err(|e| format!("无法创建目录 {}：{e}", parent.display()))?;
    }
    let tmp_name = format!(
        ".{}.{}.{}.tmp",
        path.file_name().and_then(|n| n.to_str()).unwrap_or("data"),
        std::process::id(),
        now_ms()
    );
    let tmp_path = path.with_file_name(tmp_name);
    {
        let mut f = File::create(&tmp_path)
            .map_err(|e| format!("无法创建临时文件 {}：{e}", tmp_path.display()))?;
        f.write_all(bytes)
            .map_err(|e| format!("写入临时文件失败：{e}"))?;
        let _ = f.sync_all();
    }
    if let Err(err) = fs::rename(&tmp_path, path) {
        // On Windows, retry once after removing existing destination if rename failed
        let _ = fs::remove_file(path);
        if let Err(err2) = fs::rename(&tmp_path, path) {
            let _ = fs::remove_file(&tmp_path);
            return Err(format!(
                "无法替换目标文件 {}：{err} / {err2}",
                path.display()
            ));
        }
    }
    Ok(())
}

fn test_dir_writable(dir: &Path) -> Result<(), String> {
    fs::create_dir_all(dir).map_err(|e| format!("无法创建目录 {}：{e}", dir.display()))?;
    let probe = dir.join(format!(".spectra-write-probe-{}.tmp", std::process::id()));
    fs::write(&probe, b"ok").map_err(|e| format!("目录不可写 {}：{e}", dir.display()))?;
    let _ = fs::remove_file(&probe);
    Ok(())
}

fn prune_backups(dir: &Path) {
    let bdir = backups_dir(dir);
    let Ok(entries) = fs::read_dir(&bdir) else {
        return;
    };
    let mut files: Vec<(u64, PathBuf)> = entries
        .flatten()
        .filter_map(|e| {
            let p = e.path();
            if !p.is_file() {
                return None;
            }
            let name = p.file_name()?.to_str()?;
            if !name.starts_with("cabinet-") || !name.ends_with(".json") {
                return None;
            }
            let ts = e.metadata().ok().and_then(|m| mtime_ms(&m)).unwrap_or(0);
            Some((ts, p))
        })
        .collect();
    files.sort_by(|a, b| b.0.cmp(&a.0));
    for (_, old_path) in files.into_iter().skip(MAX_BACKUPS) {
        let _ = fs::remove_file(old_path);
    }
}

fn create_cabinet_backup(data_dir: &Path, label: &str, force: bool) {
    let cabinet_path = data_dir.join(CABINET_FILE_NAME);
    if !cabinet_path.is_file() {
        return;
    }
    let now = now_secs();
    if !force {
        let lock = LAST_BACKUP_SECS.get_or_init(|| Mutex::new(0));
        if let Ok(mut guard) = lock.lock() {
            if now.saturating_sub(*guard) < BACKUP_INTERVAL_SECS {
                return;
            }
            *guard = now;
        }
    }
    let bdir = backups_dir(data_dir);
    if fs::create_dir_all(&bdir).is_err() {
        return;
    }
    let backup_file = bdir.join(format!("cabinet-{label}-{now}.json"));
    if fs::copy(&cabinet_path, &backup_file).is_ok() {
        prune_backups(data_dir);
    }
}

fn dir_files_stats(dir: &Path) -> (usize, u64) {
    let Ok(entries) = fs::read_dir(dir) else {
        return (0, 0);
    };
    let mut count = 0usize;
    let mut bytes = 0u64;
    for entry in entries.flatten() {
        if let Ok(meta) = entry.metadata() {
            if meta.is_file() {
                count += 1;
                bytes = bytes.saturating_add(meta.len());
            }
        }
    }
    (count, bytes)
}

fn read_gallery_index(data_dir: &Path) -> GalleryIndexFile {
    let path = data_dir.join(GALLERY_INDEX_FILE_NAME);
    let Ok(raw) = fs::read_to_string(&path) else {
        return GalleryIndexFile::default();
    };
    serde_json::from_str(&raw).unwrap_or_default()
}

fn write_gallery_index(data_dir: &Path, index: &GalleryIndexFile) -> Result<(), String> {
    let json = serde_json::to_string_pretty(index)
        .map_err(|e| format!("序列化图库索引失败：{e}"))?;
    atomic_write(&data_dir.join(GALLERY_INDEX_FILE_NAME), json.as_bytes())
}

fn compute_storage_info(data_dir: &Path, default_dir: &Path, is_custom: bool) -> StorageInfo {
    let cabinet_path = data_dir.join(CABINET_FILE_NAME);
    let (has_cabinet, cabinet_bytes, cabinet_updated_ms) = match fs::metadata(&cabinet_path) {
        Ok(meta) if meta.is_file() => (true, meta.len(), mtime_ms(&meta)),
        _ => (false, 0, None),
    };
    let (backup_count, _) = dir_files_stats(&backups_dir(data_dir));
    let (_, thumb_cache_bytes) = dir_files_stats(&thumbs_dir(data_dir));
    let index = read_gallery_index(data_dir);
    let gallery_count = index.items.len();
    let missing_gallery_count = index
        .items
        .iter()
        .filter(|it| !Path::new(&it.path).is_file())
        .count();

    StorageInfo {
        data_dir: data_dir.to_string_lossy().to_string(),
        default_dir: default_dir.to_string_lossy().to_string(),
        is_custom,
        has_cabinet,
        cabinet_bytes,
        cabinet_updated_ms,
        backup_count,
        gallery_count,
        missing_gallery_count,
        thumb_cache_bytes,
    }
}

fn decode_data_url(data_url: &str) -> Option<(&'static str, Vec<u8>)> {
    let (header, b64) = data_url.split_once(',')?;
    if !header.starts_with("data:") || !header.ends_with(";base64") {
        return None;
    }
    let mime = &header[5..header.len() - 7];
    let ext = match mime {
        "image/jpeg" | "image/jpg" => "jpg",
        "image/png" => "png",
        "image/webp" => "webp",
        _ => "jpg",
    };
    let bytes = base64_decode(b64)?;
    Some((ext, bytes))
}

fn encode_data_url(ext: &str, bytes: &[u8]) -> String {
    let mime = match ext.to_ascii_lowercase().as_str() {
        "png" => "image/png",
        "webp" => "image/webp",
        _ => "image/jpeg",
    };
    format!("data:{mime};base64,{}", base64_encode(bytes))
}

fn base64_encode(input: &[u8]) -> String {
    const TABLE: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut out = String::with_capacity(input.len().div_ceil(3) * 4);
    for chunk in input.chunks(3) {
        let b0 = chunk[0] as u32;
        let b1 = if chunk.len() > 1 { chunk[1] as u32 } else { 0 };
        let b2 = if chunk.len() > 2 { chunk[2] as u32 } else { 0 };
        let n = (b0 << 16) | (b1 << 8) | b2;
        out.push(TABLE[((n >> 18) & 0x3f) as usize] as char);
        out.push(TABLE[((n >> 12) & 0x3f) as usize] as char);
        out.push(if chunk.len() > 1 {
            TABLE[((n >> 6) & 0x3f) as usize] as char
        } else {
            '='
        });
        out.push(if chunk.len() > 2 {
            TABLE[(n & 0x3f) as usize] as char
        } else {
            '='
        });
    }
    out
}

fn base64_decode(input: &str) -> Option<Vec<u8>> {
    let mut vals = Vec::with_capacity(input.len());
    for b in input.bytes() {
        let v = match b {
            b'A'..=b'Z' => b - b'A',
            b'a'..=b'z' => b - b'a' + 26,
            b'0'..=b'9' => b - b'0' + 52,
            b'+' => 62,
            b'/' => 63,
            b'=' => 64,
            b'\r' | b'\n' | b' ' | b'\t' => continue,
            _ => return None,
        };
        vals.push(v);
    }
    if vals.len() % 4 != 0 {
        return None;
    }
    let mut out = Vec::with_capacity((vals.len() / 4) * 3);
    for chunk in vals.chunks_exact(4) {
        if chunk[0] == 64 || chunk[1] == 64 {
            return None;
        }
        let a = chunk[0] as u32;
        let b = chunk[1] as u32;
        out.push(((a << 2) | (b >> 4)) as u8);
        if chunk[2] != 64 {
            let c = chunk[2] as u32;
            out.push((((b & 0x0f) << 4) | (c >> 2)) as u8);
            if chunk[3] != 64 {
                let d = chunk[3] as u32;
                out.push((((c & 0x03) << 6) | d) as u8);
            }
        }
    }
    Some(out)
}

fn make_item_id(path: &str) -> String {
    let mut hasher = Sha256::new();
    hasher.update(path.as_bytes());
    hasher.update(now_ms().to_le_bytes());
    let digest = hasher.finalize();
    let hex: String = digest.iter().take(6).map(|b| format!("{b:02x}")).collect();
    format!("p-{}-{hex}", now_ms())
}

fn save_thumb_file(data_dir: &Path, id: &str, data_url: &str) -> Result<String, String> {
    let (ext, bytes) = decode_data_url(data_url)
        .ok_or_else(|| "缩略图数据格式无效".to_string())?;
    let safe_id: String = id
        .chars()
        .filter(|c| c.is_ascii_alphanumeric() || *c == '-' || *c == '_')
        .collect();
    let file_name = format!("{safe_id}.{ext}");
    let target = thumbs_dir(data_dir).join(&file_name);
    atomic_write(&target, &bytes)?;
    Ok(file_name)
}

fn load_thumb_data_url(data_dir: &Path, thumb_file: Option<&str>) -> Option<String> {
    let name = thumb_file?;
    // Guard against path traversal
    if name.contains('/') || name.contains('\\') || name.contains("..") {
        return None;
    }
    let full = thumbs_dir(data_dir).join(name);
    let bytes = fs::read(&full).ok()?;
    let ext = full.extension().and_then(|e| e.to_str()).unwrap_or("jpg");
    Some(encode_data_url(ext, &bytes))
}

fn entry_to_payload(data_dir: &Path, entry: &GalleryIndexEntry) -> GalleryItemPayload {
    let p = Path::new(&entry.path);
    allow_photo_path(p);
    let exists = p.is_file();
    let thumbnail = load_thumb_data_url(data_dir, entry.thumbnail_file.as_deref());
    GalleryItemPayload {
        id: entry.id.clone(),
        path: entry.path.clone(),
        name: entry.name.clone(),
        is_orf: entry.is_orf,
        exists,
        thumbnail,
        raw_thumbnail_revision: entry.raw_thumbnail_revision,
        size: entry.size,
        mtime_ms: entry.mtime_ms,
        added_at: entry.added_at,
    }
}

fn copy_dir_files(src: &Path, dst: &Path) -> Result<(), String> {
    if !src.is_dir() {
        return Ok(());
    }
    fs::create_dir_all(dst).map_err(|e| format!("无法创建目录 {}：{e}", dst.display()))?;
    let entries = fs::read_dir(src).map_err(|e| format!("读取目录 {} 失败：{e}", src.display()))?;
    for entry in entries.flatten() {
        let from = entry.path();
        if from.is_file() {
            if let Some(name) = from.file_name() {
                let to = dst.join(name);
                fs::copy(&from, &to)
                    .map_err(|e| format!("复制文件 {} 失败：{e}", from.display()))?;
            }
        }
    }
    Ok(())
}

fn migrate_data_contents(old_dir: &Path, new_dir: &Path) -> Result<(), String> {
    // Back up any existing cabinet in new_dir before overwriting
    create_cabinet_backup(new_dir, "pre-migrate", true);

    let old_cab = old_dir.join(CABINET_FILE_NAME);
    if old_cab.is_file() {
        let bytes = fs::read(&old_cab).map_err(|e| format!("读取原配方文件失败：{e}"))?;
        atomic_write(&new_dir.join(CABINET_FILE_NAME), &bytes)?;
    }

    let old_gallery = old_dir.join(GALLERY_INDEX_FILE_NAME);
    if old_gallery.is_file() {
        let bytes = fs::read(&old_gallery).map_err(|e| format!("读取原图库索引失败：{e}"))?;
        atomic_write(&new_dir.join(GALLERY_INDEX_FILE_NAME), &bytes)?;
    }

    copy_dir_files(&thumbs_dir(old_dir), &thumbs_dir(new_dir))?;
    let _ = copy_dir_files(&backups_dir(old_dir), &backups_dir(new_dir));
    prune_backups(new_dir);
    Ok(())
}

// ---------------------------------------------------------------- Tauri commands

#[tauri::command]
pub fn storage_get_info(app: AppHandle) -> Result<StorageInfo, String> {
    let (data_dir, default_dir, is_custom) = resolve_data_dir(&app)?;
    Ok(compute_storage_info(&data_dir, &default_dir, is_custom))
}

#[tauri::command]
pub fn storage_read_cabinet(app: AppHandle) -> Result<Option<String>, String> {
    let (data_dir, _, _) = resolve_data_dir(&app)?;
    let path = data_dir.join(CABINET_FILE_NAME);
    if !path.is_file() {
        return Ok(None);
    }
    let raw = fs::read_to_string(&path)
        .map_err(|e| format!("读取核心资产文件 {} 失败：{e}", path.display()))?;
    Ok(Some(raw))
}

#[tauri::command]
pub fn storage_write_cabinet(app: AppHandle, content: String) -> Result<(), String> {
    let (data_dir, _, _) = resolve_data_dir(&app)?;
    // Validate JSON before touching disk so corrupted text can never overwrite cabinet.json
    let parsed: serde_json::Value =
        serde_json::from_str(&content).map_err(|e| format!("无效的 JSON 配方数据：{e}"))?;
    let pretty = serde_json::to_string_pretty(&parsed)
        .map_err(|e| format!("格式化配方数据失败：{e}"))?;

    create_cabinet_backup(&data_dir, "auto", false);
    atomic_write(&data_dir.join(CABINET_FILE_NAME), pretty.as_bytes())
}

#[tauri::command]
pub async fn storage_pick_data_dir(app: AppHandle) -> Result<Option<String>, String> {
    let picked = app
        .dialog()
        .file()
        .set_title("选择 Spectra 核心资产数据目录")
        .blocking_pick_folder();
    Ok(picked
        .and_then(|p| p.into_path().ok())
        .map(|p| p.to_string_lossy().to_string()))
}

#[tauri::command]
pub fn storage_inspect_dir(path: String) -> Result<DirInspectResult, String> {
    let trimmed = path.trim();
    if trimmed.is_empty() {
        return Err("目录路径不能为空".to_string());
    }
    let dir = PathBuf::from(trimmed);
    let exists = dir.is_dir();
    let writable = test_dir_writable(&dir).is_ok();
    let cab_path = dir.join(CABINET_FILE_NAME);
    let (has_cabinet, cabinet_bytes) = match fs::metadata(&cab_path) {
        Ok(m) if m.is_file() => (true, m.len()),
        _ => (false, 0),
    };
    let gallery_count = read_gallery_index(&dir).items.len();
    Ok(DirInspectResult {
        path: dir.to_string_lossy().to_string(),
        exists,
        writable,
        has_cabinet,
        cabinet_bytes,
        gallery_count,
    })
}

#[tauri::command]
pub fn storage_change_data_dir(
    app: AppHandle,
    new_dir: String,
    mode: String,
) -> Result<StorageInfo, String> {
    let trimmed = new_dir.trim();
    if trimmed.is_empty() {
        return Err("目标目录不能为空".to_string());
    }
    let target = PathBuf::from(trimmed);
    let (old_dir, default_dir, _) = resolve_data_dir(&app)?;
    if same_dir(&old_dir, &target) {
        let is_custom = !same_dir(&target, &default_dir);
        return Ok(compute_storage_info(&target, &default_dir, is_custom));
    }

    test_dir_writable(&target)?;

    match mode.as_str() {
        "migrate" => migrate_data_contents(&old_dir, &target)?,
        "switch" => {}
        other => return Err(format!("不支持的切换模式：{other}")),
    }

    let is_custom = !same_dir(&target, &default_dir);
    let cfg = StorageConfig {
        custom_data_dir: if is_custom {
            Some(target.to_string_lossy().to_string())
        } else {
            None
        },
    };
    write_storage_config(&default_dir, &cfg)?;

    Ok(compute_storage_info(&target, &default_dir, is_custom))
}

#[tauri::command]
pub fn storage_reset_data_dir(app: AppHandle, mode: String) -> Result<StorageInfo, String> {
    let default_dir = default_data_dir(&app)?;
    storage_change_data_dir(app, default_dir.to_string_lossy().to_string(), mode)
}

#[tauri::command]
pub fn storage_read_gallery(app: AppHandle) -> Result<GalleryPayload, String> {
    let (data_dir, _, _) = resolve_data_dir(&app)?;
    let index = read_gallery_index(&data_dir);
    let items = index
        .items
        .iter()
        .map(|entry| entry_to_payload(&data_dir, entry))
        .collect();
    Ok(GalleryPayload {
        items,
        hidden: index.hidden,
    })
}

#[tauri::command]
pub fn storage_add_gallery_items(
    app: AppHandle,
    items: Vec<NewGalleryItemInput>,
) -> Result<Vec<GalleryItemPayload>, String> {
    let (data_dir, _, _) = resolve_data_dir(&app)?;
    let mut index = read_gallery_index(&data_dir);
    let mut added = Vec::with_capacity(items.len());

    for input in items {
        let path_obj = Path::new(&input.path);
        allow_photo_path(path_obj);
        let norm_new = normalize_path_key(path_obj);
        let meta = fs::metadata(path_obj).ok();
        let size = meta.as_ref().map(|m| m.len());
        let file_mtime = meta.as_ref().and_then(mtime_ms);

        // If the exact same file path is already indexed, update its thumbnail & metadata in place
        if let Some(existing) = index
            .items
            .iter_mut()
            .find(|it| normalize_path_key(Path::new(&it.path)) == norm_new)
        {
            if let Some(thumb_url) = input.thumbnail.as_deref() {
                if let Ok(file_name) = save_thumb_file(&data_dir, &existing.id, thumb_url) {
                    if let Some(old_thumb) = existing.thumbnail_file.as_deref() {
                        if old_thumb != file_name {
                            let _ = fs::remove_file(thumbs_dir(&data_dir).join(old_thumb));
                        }
                    }
                    existing.thumbnail_file = Some(file_name);
                }
            }
            if input.raw_thumbnail_revision.is_some() {
                existing.raw_thumbnail_revision = input.raw_thumbnail_revision;
            }
            existing.size = size;
            existing.mtime_ms = file_mtime;
            added.push(entry_to_payload(&data_dir, existing));
            continue;
        }

        let id = make_item_id(&input.path);
        let thumbnail_file = input
            .thumbnail
            .as_deref()
            .and_then(|u| save_thumb_file(&data_dir, &id, u).ok());
        let entry = GalleryIndexEntry {
            id,
            path: input.path,
            name: input.name,
            is_orf: input.is_orf,
            thumbnail_file,
            raw_thumbnail_revision: input.raw_thumbnail_revision,
            size,
            mtime_ms: file_mtime,
            added_at: now_ms(),
        };
        let payload = entry_to_payload(&data_dir, &entry);
        index.items.push(entry);
        added.push(payload);
    }

    write_gallery_index(&data_dir, &index)?;
    Ok(added)
}

#[tauri::command]
pub fn storage_update_gallery_thumb(
    app: AppHandle,
    id: String,
    thumbnail: String,
    revision: Option<u32>,
) -> Result<(), String> {
    let (data_dir, _, _) = resolve_data_dir(&app)?;
    let mut index = read_gallery_index(&data_dir);
    let Some(entry) = index.items.iter_mut().find(|it| it.id == id) else {
        return Ok(());
    };
    let file_name = save_thumb_file(&data_dir, &entry.id, &thumbnail)?;
    if let Some(old) = entry.thumbnail_file.as_deref() {
        if old != file_name {
            let _ = fs::remove_file(thumbs_dir(&data_dir).join(old));
        }
    }
    entry.thumbnail_file = Some(file_name);
    if let Some(rev) = revision {
        entry.raw_thumbnail_revision = Some(rev);
    }
    write_gallery_index(&data_dir, &index)
}

#[tauri::command]
pub fn storage_remove_gallery_item(
    app: AppHandle,
    id: String,
    is_builtin: bool,
) -> Result<(), String> {
    let (data_dir, _, _) = resolve_data_dir(&app)?;
    let mut index = read_gallery_index(&data_dir);
    if is_builtin {
        if !index.hidden.contains(&id) {
            index.hidden.push(id);
        }
    } else if let Some(pos) = index.items.iter().position(|it| it.id == id) {
        let removed = index.items.remove(pos);
        if let Some(thumb) = removed.thumbnail_file {
            let _ = fs::remove_file(thumbs_dir(&data_dir).join(thumb));
        }
    }
    write_gallery_index(&data_dir, &index)
}

#[tauri::command]
pub fn storage_relocate_gallery_item(
    app: AppHandle,
    id: String,
    new_path: String,
) -> Result<GalleryItemPayload, String> {
    let (data_dir, _, _) = resolve_data_dir(&app)?;
    let mut index = read_gallery_index(&data_dir);
    let Some(entry) = index.items.iter_mut().find(|it| it.id == id) else {
        return Err("找不到对应的图库条目".to_string());
    };
    let path_obj = Path::new(&new_path);
    if !path_obj.is_file() {
        return Err("所选文件不存在".to_string());
    }
    allow_photo_path(path_obj);
    let meta = fs::metadata(path_obj).ok();
    let file_name = path_obj
        .file_name()
        .and_then(|n| n.to_str())
        .map(str::to_string);
    entry.path = new_path;
    if let Some(name) = file_name {
        entry.is_orf = name.to_ascii_lowercase().ends_with(".orf");
        entry.name = name;
    }
    entry.size = meta.as_ref().map(|m| m.len());
    entry.mtime_ms = meta.as_ref().and_then(mtime_ms);
    let payload = entry_to_payload(&data_dir, entry);
    write_gallery_index(&data_dir, &index)?;
    Ok(payload)
}

#[tauri::command]
pub fn storage_clear_thumb_cache(app: AppHandle) -> Result<CacheClearResult, String> {
    let (data_dir, _, _) = resolve_data_dir(&app)?;
    let tdir = thumbs_dir(&data_dir);
    let mut freed_bytes = 0u64;
    let mut removed_files = 0usize;
    if let Ok(entries) = fs::read_dir(&tdir) {
        for entry in entries.flatten() {
            let p = entry.path();
            if p.is_file() {
                let len = entry.metadata().map(|m| m.len()).unwrap_or(0);
                if fs::remove_file(&p).is_ok() {
                    freed_bytes = freed_bytes.saturating_add(len);
                    removed_files += 1;
                }
            }
        }
    }
    let mut index = read_gallery_index(&data_dir);
    for item in &mut index.items {
        item.thumbnail_file = None;
        if item.is_orf {
            item.raw_thumbnail_revision = Some(0);
        }
    }
    write_gallery_index(&data_dir, &index)?;
    Ok(CacheClearResult {
        freed_bytes,
        removed_files,
    })
}

#[tauri::command]
pub async fn pick_photo_files(app: AppHandle) -> Result<Vec<LocalFileMeta>, String> {
    let picked = app
        .dialog()
        .file()
        .set_title("选择要导入的照片或 OM-3 RAW（仅记录路径与缩略图缓存）")
        .add_filter(
            "照片与 RAW 文件",
            &["orf", "ORF", "jpg", "jpeg", "JPG", "JPEG", "png", "PNG", "webp", "WEBP"],
        )
        .blocking_pick_files();
    let mut out = Vec::new();
    if let Some(files) = picked {
        for fp in files {
            if let Ok(path) = fp.into_path() {
                allow_photo_path(&path);
                let meta = fs::metadata(&path).ok();
                let name = path
                    .file_name()
                    .and_then(|n| n.to_str())
                    .unwrap_or("photo")
                    .to_string();
                out.push(LocalFileMeta {
                    path: path.to_string_lossy().to_string(),
                    name,
                    exists: path.is_file(),
                    size: meta.as_ref().map(|m| m.len()).unwrap_or(0),
                    mtime_ms: meta.as_ref().and_then(mtime_ms).unwrap_or(0),
                });
            }
        }
    }
    Ok(out)
}

#[tauri::command]
pub async fn pick_single_photo_file(
    app: AppHandle,
    title: Option<String>,
) -> Result<Option<LocalFileMeta>, String> {
    let picked = app
        .dialog()
        .file()
        .set_title(title.as_deref().unwrap_or("重新定位照片原文件"))
        .add_filter(
            "照片与 RAW 文件",
            &["orf", "ORF", "jpg", "jpeg", "JPG", "JPEG", "png", "PNG", "webp", "WEBP"],
        )
        .blocking_pick_file();
    let Some(fp) = picked else {
        return Ok(None);
    };
    let Ok(path) = fp.into_path() else {
        return Ok(None);
    };
    allow_photo_path(&path);
    let meta = fs::metadata(&path).ok();
    let name = path
        .file_name()
        .and_then(|n| n.to_str())
        .unwrap_or("photo")
        .to_string();
    Ok(Some(LocalFileMeta {
        path: path.to_string_lossy().to_string(),
        name,
        exists: path.is_file(),
        size: meta.as_ref().map(|m| m.len()).unwrap_or(0),
        mtime_ms: meta.as_ref().and_then(mtime_ms).unwrap_or(0),
    }))
}

#[tauri::command]
pub async fn read_local_file(
    app: AppHandle,
    path: String,
    offset: Option<u64>,
    length: Option<usize>,
) -> Result<IpcResponse, String> {
    let path_buf = PathBuf::from(&path);
    if !is_allowed_photo_path(&app, &path_buf) {
        return Err("拒绝读取未授权的本地文件路径".to_string());
    }
    tauri::async_runtime::spawn_blocking(move || {
        let mut f = File::open(&path_buf)
            .map_err(|e| format!("无法打开原文件 {}：{e}", path_buf.display()))?;
        let total = f
            .metadata()
            .map_err(|e| format!("读取文件信息失败：{e}"))?
            .len();
        let start = offset.unwrap_or(0).min(total);
        if start > 0 {
            f.seek(SeekFrom::Start(start))
                .map_err(|e| format!("定位文件偏移失败：{e}"))?;
        }
        let max_to_read = length
            .map(|n| (n as u64).min(total.saturating_sub(start)) as usize)
            .unwrap_or_else(|| (total.saturating_sub(start)).min(16 * 1024 * 1024) as usize);
        let mut buf = vec![0u8; max_to_read];
        let mut read_total = 0usize;
        while read_total < max_to_read {
            let n = f
                .read(&mut buf[read_total..])
                .map_err(|e| format!("读取原文件失败：{e}"))?;
            if n == 0 {
                break;
            }
            read_total += n;
        }
        buf.truncate(read_total);
        Ok(IpcResponse::new(buf))
    })
    .await
    .map_err(|e| format!("读取本地文件任务失败：{e}"))?
}

fn read_u16_le(bytes: &[u8], at: usize) -> Option<u16> {
    let slice = bytes.get(at..at + 2)?;
    Some(u16::from_le_bytes([slice[0], slice[1]]))
}

fn read_u32_le(bytes: &[u8], at: usize) -> Option<u32> {
    let slice = bytes.get(at..at + 4)?;
    Some(u32::from_le_bytes([slice[0], slice[1], slice[2], slice[3]]))
}

/// Extract EXIF Orientation + embedded JPEG thumbnail from the first 64 KiB of an ORF
/// (or seek directly to Olympus/OM MakerNote 0x2020 PreviewImage if no small thumb is in the header).
fn extract_orf_thumb_from_file(path: &Path) -> Result<Option<OrfEmbeddedThumb>, String> {
    let mut f = File::open(path).map_err(|e| format!("无法打开原文件 {}：{e}", path.display()))?;
    let total = f
        .metadata()
        .map_err(|e| format!("读取文件信息失败：{e}"))?
        .len();
    let head_len = (total.min(65536)) as usize;
    let mut head = vec![0u8; head_len];
    f.read_exact(&mut head)
        .map_err(|e| format!("读取文件头失败：{e}"))?;

    let mut orientation: u16 = 1;
    let mut preview_range: Option<(u64, usize)> = None;

    // Parse little-endian TIFF/ORF header (II)
    if head.len() >= 12 && head[0] == b'I' && head[1] == b'I' {
        if let Some(ifd0) = read_u32_le(&head, 4).map(|v| v as usize) {
            if let Some(n0) = read_u16_le(&head, ifd0).map(|v| v as usize) {
                let mut exif_ifd: Option<usize> = None;
                for i in 0..n0 {
                    let p = ifd0 + 2 + i * 12;
                    let Some(tag) = read_u16_le(&head, p) else { break };
                    let Some(val) = read_u32_le(&head, p + 8) else { break };
                    if tag == 0x0112 {
                        orientation = (val & 0xffff) as u16;
                    } else if tag == 0x8769 {
                        exif_ifd = Some(val as usize);
                    }
                }
                if let Some(eifd) = exif_ifd {
                    if let Some(ne) = read_u16_le(&head, eifd).map(|v| v as usize) {
                        for i in 0..ne {
                            let p = eifd + 2 + i * 12;
                            let Some(tag) = read_u16_le(&head, p) else { break };
                            let Some(base) = read_u32_le(&head, p + 8).map(|v| v as usize) else { break };
                            if tag == 0x927c && base + 18 <= head.len() {
                                let mn_ifd = if head[base..].starts_with(b"OM SYSTEM") {
                                    base + 16
                                } else if head[base..].starts_with(b"OLYMPUS") {
                                    base + 12
                                } else {
                                    continue;
                                };
                                if let Some(nm) = read_u16_le(&head, mn_ifd).map(|v| v as usize) {
                                    for j in 0..nm {
                                        let mp = mn_ifd + 2 + j * 12;
                                        let Some(mtag) = read_u16_le(&head, mp) else { break };
                                        let Some(mval) = read_u32_le(&head, mp + 8).map(|v| v as usize) else { break };
                                        if mtag == 0x2020 {
                                            let cs = base + mval;
                                            if let Some(nc) = read_u16_le(&head, cs).map(|v| v as usize) {
                                                let mut p_off = 0u64;
                                                let mut p_len = 0usize;
                                                for k in 0..nc {
                                                    let cp = cs + 2 + k * 12;
                                                    let Some(ctag) = read_u16_le(&head, cp) else { break };
                                                    let Some(cval) = read_u32_le(&head, cp + 8) else { break };
                                                    if ctag == 0x0101 {
                                                        p_off = (base as u64).saturating_add(cval as u64);
                                                    } else if ctag == 0x0102 {
                                                        p_len = cval as usize;
                                                    }
                                                }
                                                if p_off > 0 && p_len > 100 && p_len <= 8 * 1024 * 1024 {
                                                    preview_range = Some((p_off, p_len));
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // 1. Fast path: find complete small EXIF JPEG thumbnail inside first 64 KiB (< 5 ms even on SD card)
    let mut pos = 0usize;
    while pos + 4 < head.len() {
        if head[pos] == 0xff && head[pos + 1] == 0xd8 && head[pos + 2] == 0xff {
            // Find matching EOI (0xff 0xd9) inside header
            let mut end = pos + 3;
            while end + 1 < head.len() {
                if head[end] == 0xff && head[end + 1] == 0xd9 {
                    let jpeg = &head[pos..end + 2];
                    if jpeg.len() >= 1024 {
                        return Ok(Some(OrfEmbeddedThumb {
                            data_url: encode_data_url("jpg", jpeg),
                            orientation,
                        }));
                    }
                    break;
                }
                end += 1;
            }
            pos += 3;
        } else {
            pos += 1;
        }
    }

    // 2. Fallback: seek directly to MakerNote 0x2020 embedded PreviewImage JPEG (~1 MB, still ~20x faster than full RAW)
    if let Some((off, len)) = preview_range {
        if off.saturating_add(len as u64) <= total {
            f.seek(SeekFrom::Start(off))
                .map_err(|e| format!("定位内嵌预览图失败：{e}"))?;
            let mut jpeg = vec![0u8; len];
            if f.read_exact(&mut jpeg).is_ok() && jpeg.starts_with(&[0xff, 0xd8]) {
                return Ok(Some(OrfEmbeddedThumb {
                    data_url: encode_data_url("jpg", &jpeg),
                    orientation,
                }));
            }
        }
    }

    Ok(None)
}

#[tauri::command]
pub async fn read_local_orf_thumb(
    app: AppHandle,
    path: String,
) -> Result<Option<OrfEmbeddedThumb>, String> {
    let path_buf = PathBuf::from(&path);
    if !is_allowed_photo_path(&app, &path_buf) {
        return Err("拒绝读取未授权的本地文件路径".to_string());
    }
    tauri::async_runtime::spawn_blocking(move || extract_orf_thumb_from_file(&path_buf))
        .await
        .map_err(|e| format!("读取 ORF 缩略图任务失败：{e}"))?
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn previous_library_is_copied_once() {
        let parent = std::env::temp_dir().join(format!("spectra-import-{}-{}", std::process::id(),
            SystemTime::now().duration_since(UNIX_EPOCH).unwrap().as_nanos()));
        let base = parent.join("Spectra");
        fs::create_dir_all(&base).unwrap();
        for name in ["LookLab", PREVIOUS_APP] {
            let source = parent.join(name);
            fs::create_dir_all(&source).unwrap();
            fs::write(source.join(CABINET_FILE_NAME), name).unwrap();
            fs::write(config_path(&source), "{}").unwrap();
        }
        import_previous_data(&parent, &base).unwrap();
        assert_eq!(fs::read_to_string(base.join(CABINET_FILE_NAME)).unwrap(), PREVIOUS_APP);
        assert!(config_path(&base).exists());
        fs::write(base.join(CABINET_FILE_NAME), "new").unwrap();
        import_previous_data(&parent, &base).unwrap();
        assert_eq!(fs::read_to_string(base.join(CABINET_FILE_NAME)).unwrap(), "new");
        assert!(parent.join(PREVIOUS_APP).join(CABINET_FILE_NAME).exists());
        fs::remove_dir_all(parent).unwrap();
    }

    #[test]
    fn base64_roundtrip() {
        for sample in [
            b"".as_slice(),
            b"a",
            b"ab",
            b"abc",
            b"Spectra-OM3-RAW-thumb\x00\xff\xfe\x7f",
        ] {
            let encoded = base64_encode(sample);
            let decoded = base64_decode(&encoded).expect("valid base64");
            assert_eq!(decoded, sample);
        }
    }

    #[test]
    fn data_url_roundtrip() {
        let payload = [0xffu8, 0xd8, 0xff, 0xe0, 1, 2, 3, 4];
        let url = encode_data_url("jpg", &payload);
        assert!(url.starts_with("data:image/jpeg;base64,"));
        let (ext, out) = decode_data_url(&url).expect("decode data url");
        assert_eq!(ext, "jpg");
        assert_eq!(out, payload);
    }
}
