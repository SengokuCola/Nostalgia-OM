#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod drives;
mod frames;
mod patcher;
mod storage;

use serde::{Deserialize, Serialize};
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Mutex, OnceLock};
use tauri::{AppHandle, Emitter};
use tauri::ipc::Response as IpcResponse;
use tauri_plugin_dialog::DialogExt;

#[derive(Debug, Clone, Serialize)]
struct InitState {
    bundle_root: Option<String>,
    bundle_source: Option<String>,
    releases: Vec<patcher::ReleaseInfo>,
    local_stock_path: Option<String>,
    drives: Vec<drives::DriveInfo>,
    default_out_dir: String,
}

#[derive(Debug, Clone, Serialize)]
struct ProgressEvent {
    stage: String,
    percent: f32,
    message: String,
}

#[derive(Debug, Clone, Deserialize)]
struct InstallRequest {
    bundle_root: String,
    release_id: String,
    stock_path: Option<String>,
    target_dir: String,
    is_sd_card: bool,
    mode: String, // "install" | "restore"
}

fn emit_progress(app: &AppHandle, stage: &str, percent: f32, message: impl Into<String>) {
    let _ = app.emit(
        "install-progress",
        ProgressEvent {
            stage: stage.to_string(),
            percent,
            message: message.into(),
        },
    );
}

#[tauri::command]
fn get_init_state(custom_bundle_root: Option<String>) -> Result<InitState, String> {
    let resolved = match custom_bundle_root {
        Some(p) if !p.trim().is_empty() => {
            let pb = PathBuf::from(p);
            Some(patcher::resolve_bundle_path(&pb)?)
        }
        #[cfg(feature = "portable")]
        _ => Some(patcher::embedded_bundle()?),
        #[cfg(not(feature = "portable"))]
        _ => patcher::discover_bundle_root(),
    };
    let (bundle_root, bundle_source) = match resolved {
        Some((root, src)) => (Some(root), Some(src)),
        None => (None, None),
    };

    let releases = match &bundle_root {
        Some(root) => patcher::list_releases(root)?,
        None => Vec::new(),
    };

    let local_stock_path = patcher::find_local_stock(bundle_root.as_deref())
        .map(|p| p.to_string_lossy().to_string());

    let default_out_dir = patcher::persistent_work_dir(bundle_root.as_deref())
        .join("SD card files")
        .to_string_lossy()
        .to_string();

    Ok(InitState {
        bundle_root: bundle_root.map(|p| p.to_string_lossy().to_string()),
        bundle_source,
        releases,
        local_stock_path,
        drives: drives::list_removable_drives(),
        default_out_dir,
    })
}

#[tauri::command]
fn list_drives() -> Vec<drives::DriveInfo> {
    drives::list_removable_drives()
}

#[tauri::command]
async fn pick_bundle_zip(app: AppHandle) -> Result<Option<String>, String> {
    let picked = app
        .dialog()
        .file()
        .set_title("选择 Nostalgia 固件套件（Nostalgia-OM3-*.zip）")
        .add_filter("Nostalgia 固件套件 (*.zip)", &["zip", "ZIP"])
        .blocking_pick_file();
    Ok(picked
        .and_then(|p| p.into_path().ok())
        .map(|p| p.to_string_lossy().to_string()))
}

#[tauri::command]
async fn pick_bundle_dir(app: AppHandle) -> Result<Option<String>, String> {
    let picked = app
        .dialog()
        .file()
        .set_title("选择解压后的 nostalgia 固件包目录")
        .blocking_pick_folder();
    Ok(picked
        .and_then(|p| p.into_path().ok())
        .map(|p| p.to_string_lossy().to_string()))
}

#[tauri::command]
async fn pick_stock_file(app: AppHandle) -> Result<Option<String>, String> {
    let picked = app
        .dialog()
        .file()
        .set_title("选择 OM-3 原厂 1.1 固件（OLY_E_147_1100_0000_0000.BIN）")
        .add_filter("OM 固件文件", &["BIN", "bin"])
        .blocking_pick_file();
    Ok(picked.and_then(|p| p.into_path().ok()).map(|p| p.to_string_lossy().to_string()))
}

#[tauri::command]
async fn pick_output_dir(app: AppHandle) -> Result<Option<String>, String> {
    let picked = app
        .dialog()
        .file()
        .set_title("选择输出目录或 SD 卡根目录")
        .blocking_pick_folder();
    Ok(picked.and_then(|p| p.into_path().ok()).map(|p| p.to_string_lossy().to_string()))
}

#[tauri::command]
async fn run_install(app: AppHandle, req: InstallRequest) -> Result<patcher::WriteReport, String> {
    let app_handle = app.clone();
    tauri::async_runtime::spawn_blocking(move || {
        let bundle_root = PathBuf::from(&req.bundle_root);
        let target_dir = PathBuf::from(&req.target_dir);
        #[cfg(target_os = "macos")]
        let req = InstallRequest {
            is_sd_card: req.is_sd_card || target_dir.parent() == Some(Path::new("/Volumes")),
            ..req
        };

        // Restore mode works standalone using built-in OM-3 1.1 stock verification constants
        if req.mode == "restore" {
            let raw = if let Some(stock) = req.stock_path.as_ref().filter(|s| !s.trim().is_empty()) {
                emit_progress(
                    &app_handle,
                    "stock",
                    15.0,
                    format!("正在读取本地原厂固件：{}", stock),
                );
                fs::read(stock).map_err(|e| format!("读取本地原厂固件失败：{e}"))?
            } else {
                emit_progress(
                    &app_handle,
                    "download",
                    5.0,
                    "正在连接 OM Digital Solutions 官方服务器获取原厂 1.1 固件…",
                );
                let mut last_pct: i32 = -1;
                let downloaded = patcher::fetch_stock(patcher::STOCK_11_SIZE, |done, total| {
                    let ratio = if total > 0 {
                        (done as f32 / total as f32).min(1.0)
                    } else {
                        0.0
                    };
                    let pct = (5.0 + ratio * 60.0) as i32;
                    if pct != last_pct {
                        last_pct = pct;
                        let done_mb = done as f64 / (1024.0 * 1024.0);
                        let total_mb = total as f64 / (1024.0 * 1024.0);
                        emit_progress(
                            &app_handle,
                            "download",
                            pct as f32,
                            format!("正在下载 OM-3 原厂 1.1 固件… {done_mb:.1} / {total_mb:.1} MiB"),
                        );
                    }
                })?;
                let cache_base = patcher::persistent_work_dir(
                    (!req.bundle_root.trim().is_empty()).then_some(bundle_root.as_path()),
                );
                let _ = fs::write(cache_base.join(patcher::STOCK_NAME), &downloaded);
                downloaded
            };

            emit_progress(&app_handle, "verify", 72.0, "正在校验原厂 1.1 固件 SHA-256…");
            if raw.len() != patcher::STOCK_11_SIZE
                || patcher::sha256_hex(&raw) != patcher::STOCK_11_SHA256
            {
                return Err(format!(
                    "文件校验未通过：不是官方 {}（大小或 SHA-256 不一致）。",
                    patcher::STOCK_NAME
                ));
            }
            emit_progress(&app_handle, "write", 88.0, "正在将原厂 1.1 固件写入 DCOLYMP…");
            let dcolymp = target_dir.join("DCOLYMP");
            fs::create_dir_all(&dcolymp).map_err(|e| format!("创建 DCOLYMP 目录失败：{e}"))?;
            fs::write(dcolymp.join("E1479999.BIN"), &raw)
                .map_err(|e| format!("写入原厂恢复固件失败：{e}"))?;
            emit_progress(&app_handle, "done", 100.0, "原厂 1.1 恢复固件已写入完成！");
            return Ok(patcher::WriteReport {
                version: "原厂 1.1".to_string(),
                target_dir: target_dir.to_string_lossy().to_string(),
                restore_path: dcolymp.join("E1479999.BIN").to_string_lossy().to_string(),
                preserved_user_profiles: true,
                written_om3mod_files: Vec::new(),
            });
        }

        let releases = patcher::list_releases(&bundle_root)?;
        let is_newest = releases
            .first()
            .map(|r| r.id == req.release_id)
            .unwrap_or(false);

        let patch_path = bundle_root
            .join("releases")
            .join(&req.release_id)
            .join("patch.json");
        let patch_text = fs::read_to_string(&patch_path)
            .map_err(|e| format!("读取补丁配置失败（{}）：{e}", patch_path.display()))?;
        let patch: patcher::PatchSpec =
            serde_json::from_str(&patch_text).map_err(|e| format!("解析 patch.json 失败：{e}"))?;

        // Step 1: Load or download stock 1.1 firmware
        let raw = if let Some(stock) = req.stock_path.as_ref().filter(|s| !s.trim().is_empty()) {
            emit_progress(
                &app_handle,
                "stock",
                10.0,
                format!("正在读取本地原厂固件：{}", stock),
            );
            fs::read(stock).map_err(|e| format!("读取本地原厂固件失败：{e}"))?
        } else {
            emit_progress(
                &app_handle,
                "download",
                5.0,
                "正在连接 OM Digital Solutions 官方服务器获取原厂 1.1 固件…",
            );
            let mut last_pct: i32 = -1;
            let downloaded = patcher::fetch_stock(patch.stock_size, |done, total| {
                let ratio = if total > 0 {
                    (done as f32 / total as f32).min(1.0)
                } else {
                    0.0
                };
                let pct = (5.0 + ratio * 55.0) as i32;
                if pct != last_pct {
                    last_pct = pct;
                    let done_mb = done as f64 / (1024.0 * 1024.0);
                    let total_mb = total as f64 / (1024.0 * 1024.0);
                    emit_progress(
                        &app_handle,
                        "download",
                        pct as f32,
                        format!("正在下载 OM-3 原厂 1.1 固件… {done_mb:.1} / {total_mb:.1} MiB"),
                    );
                }
            })?;

            // Cache next to persistent work dir (bundle dir or Spectra exe, never inside temp)
            let cache_base = patcher::persistent_work_dir(Some(&bundle_root));
            let _ = fs::write(cache_base.join(patcher::STOCK_NAME), &downloaded);
            downloaded
        };

        // Step 2: Patch & verify
        emit_progress(
            &app_handle,
            "patch",
            68.0,
            format!("正在校验原厂固件并生成 {} 补丁包…", patch.version),
        );
        let pkg = patcher::apply_patch(&raw, &patch)?;

        // Step 3: Write to SD card or output folder
        emit_progress(
            &app_handle,
            "write",
            85.0,
            if req.is_sd_card {
                "正在安全写入 SD 卡（自动保留已有个人配方）并备份原厂固件…"
            } else {
                "正在输出 DCOLYMP、OM3MOD 与 restore 备份文件…"
            },
        );
        let report = patcher::write_sd_output(
            &bundle_root,
            &req.release_id,
            is_newest,
            &patch,
            &pkg,
            &raw,
            &target_dir,
            req.is_sd_card,
        )?;

        emit_progress(&app_handle, "done", 100.0, "写入并校验完成！");
        Ok(report)
    })
    .await
    .map_err(|e| format!("后台任务异常退出：{e}"))?
}

static EMBEDDED_RAW_CACHE: OnceLock<Mutex<Option<(String, Vec<u8>)>>> = OnceLock::new();

#[tauri::command]
async fn read_embedded_raw(
    app: AppHandle,
    id: String,
    offset: Option<usize>,
    length: Option<usize>,
) -> Result<IpcResponse, String> {
    if !id.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_' || b == b'-') {
        return Err("无效的样片 ID".to_string());
    }
    tauri::async_runtime::spawn_blocking(move || {
        let cache = EMBEDDED_RAW_CACHE.get_or_init(|| Mutex::new(None));
        let mut guard = cache.lock().map_err(|_| "样片缓存锁定失败".to_string())?;
        let need_load = guard.as_ref().map(|(k, _)| k != &id).unwrap_or(true);
        if need_load {
            let rel_path = format!("samples/raw/{id}.ORF");
            let bytes = app
                .asset_resolver()
                .get(rel_path.clone())
                .or_else(|| app.asset_resolver().get(format!("/{rel_path}")))
                .map(|a| a.bytes)
                .or_else(|| {
                    let target = format!("{id}.orf").to_ascii_lowercase();
                    app.asset_resolver()
                        .iter()
                        .find(|(k, _)| k.to_ascii_lowercase().ends_with(&target))
                        .map(|(_, b)| b.into_owned())
                })
                .ok_or_else(|| format!("未找到内嵌样片：{rel_path}"))?;
            *guard = Some((id.clone(), bytes));
        }
        let data = &guard.as_ref().unwrap().1;
        let start = offset.unwrap_or(0).min(data.len());
        let end = length
            .map(|n| start.saturating_add(n).min(data.len()))
            .unwrap_or(data.len());
        Ok(IpcResponse::new(data[start..end].to_vec()))
    })
    .await
    .map_err(|e| format!("读取内嵌样片失败：{e}"))?
}

#[tauri::command]
fn open_in_explorer(path: String) -> Result<(), String> {
    let p = Path::new(&path);
    let dir = if p.is_file() {
        p.parent().unwrap_or(p)
    } else {
        p
    };
    #[cfg(windows)]
    {
        std::process::Command::new("explorer")
            .arg(dir)
            .spawn()
            .map_err(|e| format!("无法打开资源管理器：{e}"))?;
    }
    #[cfg(target_os = "macos")]
    {
        std::process::Command::new("open")
            .arg(dir)
            .spawn()
            .map_err(|e| format!("无法打开访达：{e}"))?;
    }
    #[cfg(all(unix, not(target_os = "macos")))]
    {
        std::process::Command::new("xdg-open")
            .arg(dir)
            .spawn()
            .map_err(|e| format!("无法打开文件管理器：{e}"))?;
    }
    Ok(())
}

#[tauri::command]
async fn save_ep1_zip(app: AppHandle, request: tauri::ipc::Request<'_>) -> Result<Option<String>, String> {
    let tauri::ipc::InvokeBody::Raw(bytes) = request.body() else {
        return Err("缺少 E-P1 刷机包".into());
    };
    let Some(file) = app.dialog().file()
        .set_file_name(concat!("Nostalgia-EP1-v", env!("CARGO_PKG_VERSION"), "-Alpha-SD.zip"))
        .add_filter("ZIP", &["zip"]).blocking_save_file() else { return Ok(None) };
    let path = file.into_path().map_err(|e| e.to_string())?;
    fs::write(&path, bytes).map_err(|e| e.to_string())?;
    Ok(Some(path.to_string_lossy().into_owned()))
}

fn main() {
    tauri::Builder::default()
        .plugin(tauri_plugin_dialog::init())
        .invoke_handler(tauri::generate_handler![
            get_init_state,
            save_ep1_zip,
            list_drives,
            pick_bundle_zip,
            pick_bundle_dir,
            pick_stock_file,
            pick_output_dir,
            run_install,
            open_in_explorer,
            read_embedded_raw,
            storage::storage_get_info,
            storage::storage_read_cabinet,
            storage::storage_write_cabinet,
            storage::storage_pick_data_dir,
            storage::storage_inspect_dir,
            storage::storage_change_data_dir,
            storage::storage_reset_data_dir,
            storage::storage_read_gallery,
            storage::storage_add_gallery_items,
            storage::storage_update_gallery_thumb,
            storage::storage_remove_gallery_item,
            storage::storage_relocate_gallery_item,
            storage::storage_clear_thumb_cache,
            storage::pick_photo_files,
            storage::pick_single_photo_file,
            storage::read_local_file,
            storage::read_local_orf_thumb
        ])
        .run(tauri::generate_context!())
        .expect("error while running Spectra");
}
