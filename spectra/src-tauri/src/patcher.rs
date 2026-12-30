use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::cmp::Ordering;
use std::fs;
use std::io::Read;
use std::path::{Path, PathBuf};
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use crate::frames;

pub const STOCK_NAME: &str = "OLY_E_147_1100_0000_0000.BIN";
pub const STOCK_NAMES: [&str; 2] = [STOCK_NAME, "OLY_E_147_1100_0000_0000_3.BIN"];
pub const STOCK_11_SIZE: usize = 240_517_120;
pub const STOCK_11_SHA256: &str =
    "8c133084414533159f587bf46bfb4152714c4074312a47c8d8503e33d605696d";

const PERM: [usize; 16] = [1, 3, 0, 2, 6, 4, 7, 5, 11, 10, 9, 8, 13, 14, 12, 15];
const INV: [usize; 16] = [2, 0, 3, 1, 5, 7, 4, 6, 11, 10, 9, 8, 14, 12, 13, 15];

const CARD_SYSTEM_FILES: [&str; 6] = [
    "GUIDES.BIN",
    "LABELS.BIN",
    "TONES.BIN",
    "A53BENCH.DAT",
    "S2SHIFT.DAT",
    "AIRDROP.DAT",
];
const FILM_DEFAULT_FILES: [&str; 3] = ["CURVES.BIN", "LOOKS.BIN", "PHYS.BIN"];
const EXISTING_PROFILE_FILES: [&str; 4] = ["LOOKS.BIN", "CURVES.BIN", "PROFILES.BIN", "PHYS.BIN"];

fn is_physical_slot_file(name: &str) -> bool {
    let bytes = name.as_bytes();
    if bytes.len() != 7 || bytes[0] != b'P' || !bytes[1].is_ascii_digit() || !bytes[2].is_ascii_digit() || bytes[3] != b'.' {
        return false;
    }
    let ext = &name[4..];
    ext.eq_ignore_ascii_case("PHF") || ext.eq_ignore_ascii_case("Y33")
}

#[derive(Debug, Clone, Deserialize)]
pub struct FramesSpec {
    pub component: usize,
    pub base: String,
    pub layers: Vec<[u32; 7]>,
}

#[derive(Debug, Clone, Deserialize)]
pub struct PatchSpec {
    pub name: String,
    pub version: String,
    #[serde(default)]
    pub description: String,
    pub stock_file: String,
    pub stock_sha256: String,
    pub stock_size: usize,
    pub main_sha256_before: String,
    pub main_sha256_after: String,
    pub result_sha256: String,
    #[serde(default)]
    pub system_sha256: std::collections::BTreeMap<String, String>,
    pub main_base: String,
    pub runs: Vec<[String; 2]>,
    pub frames: Option<FramesSpec>,
}

#[derive(Debug, Clone, Serialize)]
pub struct ReleaseInfo {
    pub id: String,
    pub name: String,
    pub version: String,
    pub description: String,
    pub stock_file: String,
    pub stock_size: usize,
    pub has_om3mod: bool,
    pub dir: String,
}

#[derive(Debug, Clone, Serialize)]
pub struct WriteReport {
    pub version: String,
    pub target_dir: String,
    pub restore_path: String,
    pub preserved_user_profiles: bool,
    pub written_om3mod_files: Vec<String>,
}

struct Component {
    hdr: Vec<u8>,
    enc: Vec<u8>,
    trl: Vec<u8>,
}

pub fn sha256_hex(data: &[u8]) -> String {
    let digest = Sha256::digest(data);
    let mut out = String::with_capacity(64);
    for b in digest {
        use std::fmt::Write;
        let _ = write!(&mut out, "{:02x}", b);
    }
    out
}

fn shuffle(data: &[u8], perm: &[usize; 16]) -> Vec<u8> {
    let mut out = vec![0u8; data.len()];
    for (dst, src) in out.chunks_exact_mut(16).zip(data.chunks_exact(16)) {
        for i in 0..16 {
            dst[i] = src[perm[i]] ^ 0xff;
        }
    }
    out
}

pub fn decode(enc: &[u8]) -> Vec<u8> {
    shuffle(enc, &PERM)
}

pub fn encode(dec: &[u8]) -> Vec<u8> {
    shuffle(dec, &INV)
}

pub fn wordsum(data: &[u8]) -> u32 {
    let mut sum = 0u32;
    for chunk in data.chunks_exact(4) {
        sum = sum.wrapping_add(u32::from_le_bytes([chunk[0], chunk[1], chunk[2], chunk[3]]));
    }
    sum
}

fn parse_hex_u32(s: &str) -> Result<u32, String> {
    let trimmed = s.trim().trim_start_matches("0x").trim_start_matches("0X");
    u32::from_str_radix(trimmed, 16).map_err(|e| format!("无效的十六进制地址 {s}: {e}"))
}

fn decode_hex_bytes(hex: &str) -> Result<Vec<u8>, String> {
    let bytes = hex.as_bytes();
    if bytes.len() % 2 != 0 {
        return Err("补丁十六进制数据长度不是偶数".to_string());
    }
    let mut out = Vec::with_capacity(bytes.len() / 2);
    for pair in bytes.chunks_exact(2) {
        let hi = (pair[0] as char)
            .to_digit(16)
            .ok_or_else(|| "补丁包含非法十六进制字符".to_string())?;
        let lo = (pair[1] as char)
            .to_digit(16)
            .ok_or_else(|| "补丁包含非法十六进制字符".to_string())?;
        out.push(((hi << 4) | lo) as u8);
    }
    Ok(out)
}

fn parse(data: &[u8]) -> Result<Vec<Component>, String> {
    let mut comps = Vec::new();
    let mut pos = 0usize;
    while pos < data.len() {
        if pos + 32 > data.len() {
            return Err(format!("不是有效的 OM 固件包（偏移 {pos:#x} 处头部不完整）"));
        }
        let hdr = &data[pos..pos + 32];
        if &hdr[..2] != b"OE" {
            return Err(format!("不是有效的 OM 固件包（偏移 {pos:#x} 处缺少 OE 标志）"));
        }
        let length = u32::from_le_bytes([hdr[12], hdr[13], hdr[14], hdr[15]]) as usize;
        if length % 16 != 0 || pos + 64 + length > data.len() {
            return Err(format!("偏移 {pos:#x} 处组件长度异常"));
        }
        let enc = &data[pos + 32..pos + 32 + length];
        let trl = &data[pos + 32 + length..pos + 64 + length];
        if trl[..28] != hdr[..28] {
            return Err(format!("偏移 {pos:#x} 处组件头尾校验不一致"));
        }
        comps.push(Component {
            hdr: hdr.to_vec(),
            enc: enc.to_vec(),
            trl: trl.to_vec(),
        });
        pos += 64 + length;
    }
    Ok(comps)
}

fn white_frames(comp: &Component, spec: &FramesSpec) -> Result<Vec<u8>, String> {
    let base = parse_hex_u32(&spec.base)? as usize;
    let mut enc = comp.enc.clone();
    let mut trl = comp.trl.clone();

    let region = |enc_buf: &[u8], o: usize, n: usize| -> Result<(usize, Vec<u8>), String> {
        let lo = o & !15;
        let hi = (o + n + 15) & !15;
        if hi > enc_buf.len() {
            return Err("相框资源位置超出固件组件范围".to_string());
        }
        Ok((lo, decode(&enc_buf[lo..hi])))
    };

    let (dlo, d) = region(&enc, 0x400, 16 * 32)?;
    let mut delta: u32 = 0;

    for &[k, w, h, x0, x1, y0, y1] in &spec.layers {
        let dir_off = 0x400 + 16 * (k as usize) - dlo;
        let a = u32::from_le_bytes([d[dir_off], d[dir_off + 1], d[dir_off + 2], d[dir_off + 3]])
            as usize;
        let n = u32::from_le_bytes([
            d[dir_off + 4],
            d[dir_off + 5],
            d[dir_off + 6],
            d[dir_off + 7],
        ]) as usize;
        if a < base {
            return Err(format!("相框层 {k} 地址异常"));
        }
        let o = a - base;
        let (lo, mut reg) = region(&enc, o, n)?;
        let hd = frames::header(w as u16, h as u16);
        let entry_start = o - lo;
        let jpeg_start = entry_start + 0x20;
        if jpeg_start + hd.len() > reg.len()
            || reg[jpeg_start..jpeg_start + hd.len()] != hd[..]
            || reg[entry_start..jpeg_start].iter().any(|&b| b != 0)
        {
            return Err(format!("相框图层 {k} 与原厂 1.1 固件不匹配"));
        }
        let new_jpg = frames::layer(w as u16, h as u16, Some((x0, x1, y0, y1)));
        if new_jpg.len() > n - 0x20 {
            return Err(format!("相框图层 {k} 空间不足"));
        }
        let old_sum = wordsum(&reg);
        let entry_end = entry_start + n;
        reg[jpeg_start..jpeg_start + new_jpg.len()].copy_from_slice(&new_jpg);
        reg[jpeg_start + new_jpg.len()..entry_end].fill(0);
        let new_sum = wordsum(&reg);
        delta = delta.wrapping_add(new_sum.wrapping_sub(old_sum));
        let reencoded = encode(&reg);
        enc[lo..lo + reencoded.len()].copy_from_slice(&reencoded);
    }

    let old_trl_sum = u32::from_le_bytes([trl[28], trl[29], trl[30], trl[31]]);
    let new_trl_sum = old_trl_sum.wrapping_sub(delta);
    trl[28..32].copy_from_slice(&new_trl_sum.to_le_bytes());

    let mut out = Vec::with_capacity(comp.hdr.len() + enc.len() + trl.len());
    out.extend_from_slice(&comp.hdr);
    out.extend_from_slice(&enc);
    out.extend_from_slice(&trl);
    Ok(out)
}

pub fn apply_patch(raw: &[u8], patch: &PatchSpec) -> Result<Vec<u8>, String> {
    if raw.len() != patch.stock_size || sha256_hex(raw) != patch.stock_sha256 {
        return Err(format!(
            "文件校验未通过：不是官方 {}（大小或 SHA-256 不一致）。仅支持 OM-3 原厂 1.1 固件。",
            patch.stock_file
        ));
    }

    let comps = parse(raw)?;
    if comps.is_empty() {
        return Err("固件包中未找到有效组件".to_string());
    }

    let mut main = decode(&comps[0].enc);
    if sha256_hex(&main) != patch.main_sha256_before {
        return Err("解码后的主固件与预期原厂 1.1 固件不一致".to_string());
    }

    let base = parse_hex_u32(&patch.main_base)? as usize;
    for [addr_str, hex_data] in &patch.runs {
        let addr = parse_hex_u32(addr_str)? as usize;
        if addr < base {
            return Err(format!("补丁地址 {addr_str} 低于主固件基址"));
        }
        let off = addr - base;
        let bytes = decode_hex_bytes(hex_data)?;
        if off + bytes.len() > main.len() {
            return Err(format!("补丁地址 {addr_str} 超出主固件边界"));
        }
        main[off..off + bytes.len()].copy_from_slice(&bytes);
    }

    if sha256_hex(&main) != patch.main_sha256_after {
        return Err("内部校验失败：打完补丁的主固件 SHA-256 不匹配".to_string());
    }

    let hdr = &comps[0].hdr;
    let mut trl = comps[0].trl.clone();
    trl[28..32].fill(0);
    let checksum = wordsum(hdr)
        .wrapping_add(wordsum(&main))
        .wrapping_add(wordsum(&trl))
        .wrapping_neg();
    trl[28..32].copy_from_slice(&checksum.to_le_bytes());

    let mut parts: Vec<Vec<u8>> = Vec::with_capacity(comps.len());
    let mut part0 = Vec::with_capacity(hdr.len() + main.len() + trl.len());
    part0.extend_from_slice(hdr);
    part0.extend_from_slice(&encode(&main));
    part0.extend_from_slice(&trl);
    parts.push(part0);

    for c in &comps[1..] {
        let mut p = Vec::with_capacity(c.hdr.len() + c.enc.len() + c.trl.len());
        p.extend_from_slice(&c.hdr);
        p.extend_from_slice(&c.enc);
        p.extend_from_slice(&c.trl);
        parts.push(p);
    }

    if let Some(frames_spec) = &patch.frames {
        let k = frames_spec.component;
        if k >= comps.len() {
            return Err("相框组件索引超出范围".to_string());
        }
        parts[k] = white_frames(&comps[k], frames_spec)?;
    }

    let mut pkg = Vec::with_capacity(raw.len());
    for p in parts {
        pkg.extend_from_slice(&p);
    }

    if pkg.len() != raw.len() || sha256_hex(&pkg) != patch.result_sha256 {
        return Err("内部校验失败：生成的升级包 SHA-256 与预期不一致".to_string());
    }

    let reparsed = parse(&pkg)?;
    if decode(&reparsed[0].enc) != main {
        return Err("内部校验失败：重编码回读验证未通过".to_string());
    }

    Ok(pkg)
}

fn utc_timestamp_compact() -> String {
    let secs = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_secs();
    let days = (secs / 86_400) as i64;
    let rem = secs % 86_400;
    let hour = rem / 3600;
    let min = (rem % 3600) / 60;
    let sec = rem % 60;

    // Howard Hinnant's civil_from_days algorithm
    let z = days + 719_468;
    let era = if z >= 0 { z } else { z - 146_096 } / 146_097;
    let doe = (z - era * 146_097) as u64;
    let yoe = (doe - doe / 1460 + doe / 36524 - doe / 146_096) / 365;
    let y = yoe as i64 + era * 400;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let d = doy - (153 * mp + 2) / 5 + 1;
    let m = if mp < 10 { mp + 3 } else { mp - 9 };
    let year = y + if m <= 2 { 1 } else { 0 };
    format!("{year:04}{m:02}{d:02}{hour:02}{min:02}{sec:02}")
}

fn extract_xml_tag(xml: &str, tag: &str) -> Option<String> {
    let open = format!("<{tag}>");
    let close = format!("</{tag}>");
    let start = xml.find(&open)? + open.len();
    let end = xml[start..].find(&close)? + start;
    Some(
        xml[start..end]
            .trim()
            .replace("&amp;", "&")
            .replace("&lt;", "<")
            .replace("&gt;", ">"),
    )
}

pub fn fetch_stock<F>(expected_size: usize, mut on_progress: F) -> Result<Vec<u8>, String>
where
    F: FnMut(usize, usize),
{
    let client = reqwest::blocking::Client::builder()
        .connect_timeout(Duration::from_secs(30))
        .timeout(Duration::from_secs(300))
        .build()
        .map_err(|e| format!("初始化网络客户端失败：{e}"))?;

    let t = utc_timestamp_compact();
    let req_body = format!(
        "<?xml version='1.0' encoding='utf-8'?><firmware_demand><revision>0001</revision>\
<mac_address>00-00-00-00-00-00</mac_address><time>{t}</time><language>ENU</language>\
<application>FWUT</application><type>0000</type><version>00005000</version><os>WIN</os>\
<country_code>0001</country_code><hardwares><firmup_mode>0</firmup_mode><hardware_info>\
<hard_code>OLYE147000000000</hard_code><firmware_version>00001000</firmware_version>\
<serial_no>000000000</serial_no></hardware_info></hardwares></firmware_demand>"
    );

    let resp = client
        .post("https://fw01.om-digitalsolutions.net/ww_inform/fcache.do")
        .header("User-Agent", "Olympus")
        .header("Content-Type", "text/xml; Charset=UTF-8")
        .body(req_body)
        .send()
        .map_err(|e| format!("连接 OM 官方更新服务器失败：{e}"))?;

    if !resp.status().is_success() {
        return Err(format!(
            "OM 官方服务器返回异常状态码：{}",
            resp.status().as_u16()
        ));
    }

    let xml = resp
        .text()
        .map_err(|e| format!("读取 OM 服务器响应失败：{e}"))?;

    let file_name = extract_xml_tag(&xml, "file_name")
        .ok_or_else(|| "OM 服务器响应中未找到固件文件名".to_string())?;
    if !STOCK_NAMES.contains(&file_name.as_str()) {
        return Err(format!(
            "OM 服务器当前提供的是 {file_name}，而非原厂 1.1（{STOCK_NAME}）。请手动选择本地 1.1 固件文件。"
        ));
    }

    let url = extract_xml_tag(&xml, "url")
        .ok_or_else(|| "OM 服务器响应中未找到固件下载地址".to_string())?;

    let mut dl = client
        .get(&url)
        .header("User-Agent", "Olympus")
        .send()
        .map_err(|e| format!("下载原厂固件失败：{e}"))?;

    if !dl.status().is_success() {
        return Err(format!(
            "下载原厂固件失败，HTTP 状态码：{}",
            dl.status().as_u16()
        ));
    }

    let total = dl
        .content_length()
        .map(|n| n as usize)
        .filter(|&n| n > 0)
        .unwrap_or(expected_size);

    let mut buf = Vec::with_capacity(total);
    let mut chunk = vec![0u8; 256 * 1024];
    on_progress(0, total);
    loop {
        let n = dl
            .read(&mut chunk)
            .map_err(|e| format!("下载原厂固件中断：{e}"))?;
        if n == 0 {
            break;
        }
        buf.extend_from_slice(&chunk[..n]);
        on_progress(buf.len(), total);
    }
    Ok(buf)
}

fn version_key(v: &str) -> (Vec<u32>, bool, String) {
    let trimmed = v.trim_start_matches('v');
    let (num_part, pre_part) = match trimmed.split_once('-') {
        Some((a, b)) => (a, b),
        None => (trimmed, ""),
    };
    let nums = num_part
        .split('.')
        .map(|s| s.parse::<u32>().unwrap_or(0))
        .collect::<Vec<_>>();
    (nums, pre_part.is_empty(), pre_part.to_string())
}

pub fn temp_kits_root() -> PathBuf {
    std::env::temp_dir().join("nostalgia-spectra-kits")
}

pub fn is_temp_kit_path(p: &Path) -> bool {
    p.starts_with(temp_kits_root())
}

pub fn persistent_work_dir(bundle_root: Option<&Path>) -> PathBuf {
    if let Some(root) = bundle_root {
        if !root.as_os_str().is_empty() && !is_temp_kit_path(root) {
            return root.to_path_buf();
        }
    }
    #[cfg(target_os = "macos")]
    if let Some(home) = std::env::var_os("HOME") {
        let dir = PathBuf::from(home).join("Library/Application Support/Spectra/Firmware");
        if fs::create_dir_all(&dir).is_ok() { return dir; }
    }
    std::env::current_exe()
        .ok()
        .and_then(|e| e.parent().map(|d| d.to_path_buf()))
        .or_else(|| std::env::current_dir().ok())
        .unwrap_or_else(|| PathBuf::from("."))
}

fn find_release_root_in_dir(dir: &Path) -> Option<PathBuf> {
    if has_any_release(dir) {
        return Some(dir.to_path_buf());
    }
    let mut subs: Vec<PathBuf> = fs::read_dir(dir)
        .ok()?
        .flatten()
        .map(|e| e.path())
        .filter(|p| p.is_dir())
        .collect();
    subs.sort_by(|a, b| b.file_name().cmp(&a.file_name()));
    for sub in subs {
        if has_any_release(&sub) {
            return Some(sub);
        }
    }
    None
}

pub fn extract_bundle_zip(zip_path: &Path) -> Result<PathBuf, String> {
    let raw = fs::read(zip_path)
        .map_err(|e| format!("无法读取固件套件 {}：{e}", zip_path.display()))?;

    let stem: String = zip_path
        .file_stem()
        .and_then(|s| s.to_str())
        .unwrap_or("kit")
        .chars()
        .map(|c| {
            if c.is_ascii_alphanumeric() || c == '-' || c == '_' || c == '.' {
                c
            } else {
                '_'
            }
        })
        .collect();
    extract_archive(&raw, &stem)
}

#[cfg(feature = "portable")]
pub fn embedded_bundle() -> Result<(PathBuf, String), String> {
    let data = include_bytes!("../target/om3.zip");
    let root = extract_archive(data, "builtin")?;
    let version = concat!("v", env!("CARGO_PKG_VERSION"));
    if !root.join("releases").join(version).join("patch.json").is_file() {
        return Err("内置 OM-3 补丁版本不匹配".into());
    }
    Ok((root, "Spectra 内置".into()))
}

fn extract_archive(raw: &[u8], stem: &str) -> Result<PathBuf, String> {
    let hash_prefix = &sha256_hex(raw)[..16];
    let cache_dir = temp_kits_root().join(format!("{stem}-{hash_prefix}"));
    let marker = cache_dir.join(".complete");

    if marker.is_file() {
        if let Some(root) = find_release_root_in_dir(&cache_dir) {
            return Ok(root);
        }
    }

    if cache_dir.exists() {
        let _ = fs::remove_dir_all(&cache_dir);
    }
    fs::create_dir_all(&cache_dir)
        .map_err(|e| format!("无法创建套件临时解压目录：{e}"))?;

    let cursor = std::io::Cursor::new(raw);
    let mut archive = zip::ZipArchive::new(cursor)
        .map_err(|e| format!("无法打开 .zip 套件（文件可能已损坏）：{e}"))?;

    for idx in 0..archive.len() {
        let mut entry = archive
            .by_index(idx)
            .map_err(|e| format!("读取 .zip 条目失败：{e}"))?;
        let Some(rel) = entry.enclosed_name().map(|p| p.to_path_buf()) else {
            continue;
        };
        let out_path = cache_dir.join(rel);
        if entry.is_dir() {
            fs::create_dir_all(&out_path)
                .map_err(|e| format!("解压创建目录失败：{e}"))?;
        } else {
            if let Some(parent) = out_path.parent() {
                fs::create_dir_all(parent)
                    .map_err(|e| format!("解压创建父目录失败：{e}"))?;
            }
            let mut out_file = fs::File::create(&out_path)
                .map_err(|e| format!("解压写出文件失败：{e}"))?;
            std::io::copy(&mut entry, &mut out_file)
                .map_err(|e| format!("解压文件内容失败：{e}"))?;
        }
    }

    let root = find_release_root_in_dir(&cache_dir).ok_or_else(|| {
        let _ = fs::remove_dir_all(&cache_dir);
        "该 .zip 文件中未找到 releases/<版本>/patch.json，请选择完整的旧版补丁包。".to_string()
    })?;
    let _ = fs::write(&marker, b"ok");
    Ok(root)
}

pub fn resolve_bundle_path(path: &Path) -> Result<(PathBuf, String), String> {
    if path.is_file() {
        let is_zip = path
            .extension()
            .and_then(|e| e.to_str())
            .map(|e| e.eq_ignore_ascii_case("zip"))
            .unwrap_or(false);
        if !is_zip {
            return Err("仅支持选择 Nostalgia-OM3-*.zip 套件文件或解压后的文件夹。".to_string());
        }
        let root = extract_bundle_zip(path)?;
        return Ok((root, path.to_string_lossy().to_string()));
    }
    if path.is_dir() {
        if let Some(root) = find_release_root_in_dir(path) {
            let display = root.to_string_lossy().to_string();
            return Ok((root, display));
        }
    }
    Err("所选文件或目录中未找到 releases/<版本>/patch.json，请选择 Nostalgia-OM3-*.zip 套件或解压后的 nostalgia 文件夹。".to_string())
}

#[cfg(not(feature = "portable"))]
pub fn discover_bundle_root() -> Option<(PathBuf, String)> {
    let mut dir_candidates = Vec::new();
    let mut zip_scan_dirs = Vec::new();
    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            dir_candidates.push(dir.to_path_buf());
            zip_scan_dirs.push(dir.to_path_buf());
            for anc in dir.ancestors().skip(1).take(4) {
                dir_candidates.push(anc.to_path_buf());
            }
        }
    }
    if let Ok(cwd) = std::env::current_dir() {
        dir_candidates.push(cwd.clone());
        zip_scan_dirs.push(cwd.clone());
        for anc in cwd.ancestors().skip(1).take(3) {
            dir_candidates.push(anc.to_path_buf());
        }
    }
    if let Ok(profile) = std::env::var("USERPROFILE") {
        zip_scan_dirs.push(PathBuf::from(&profile).join("Downloads"));
    } else if let Ok(home) = std::env::var("HOME") {
        zip_scan_dirs.push(PathBuf::from(&home).join("Downloads"));
    }

    for cand in dir_candidates {
        if has_any_release(&cand) {
            let display = cand.to_string_lossy().to_string();
            return Some((cand, display));
        }
    }

    // Fallback: auto-discover Nostalgia-OM3-*.zip in program folder, cwd, or Downloads
    for dir in zip_scan_dirs {
        let Ok(entries) = fs::read_dir(&dir) else {
            continue;
        };
        let mut zips: Vec<PathBuf> = entries
            .flatten()
            .map(|e| e.path())
            .filter(|p| {
                p.is_file()
                    && p.extension()
                        .and_then(|e| e.to_str())
                        .map(|e| e.eq_ignore_ascii_case("zip"))
                        .unwrap_or(false)
                    && p.file_name()
                        .and_then(|n| n.to_str())
                        .map(|n| {
                            let name = n.to_ascii_lowercase();
                            name.starts_with("nostalgia-v") || name.starts_with("nostalgia-om3-v")
                        })
                        .unwrap_or(false)
            })
            .collect();
        zips.sort_by(|a, b| {
            let ka = a
                .file_stem()
                .and_then(|s| s.to_str())
                .map(|s| {
                    let name = s.to_ascii_lowercase();
                    version_key(name.trim_start_matches("nostalgia-om3-").trim_start_matches("nostalgia-"))
                });
            let kb = b
                .file_stem()
                .and_then(|s| s.to_str())
                .map(|s| {
                    let name = s.to_ascii_lowercase();
                    version_key(name.trim_start_matches("nostalgia-om3-").trim_start_matches("nostalgia-"))
                });
            kb.cmp(&ka).then_with(|| b.cmp(a))
        });
        for zp in zips {
            if let Ok(root) = extract_bundle_zip(&zp) {
                return Some((root, zp.to_string_lossy().to_string()));
            }
        }
    }
    None
}

fn is_nostalgia_patch(spec: &PatchSpec) -> bool {
    spec.name.to_ascii_lowercase().contains("nostalgia")
}

pub fn has_any_release(root: &Path) -> bool {
    let rel_dir = root.join("releases");
    if let Ok(entries) = fs::read_dir(rel_dir) {
        for entry in entries.flatten() {
            let patch_path = entry.path().join("patch.json");
            if let Ok(text) = fs::read_to_string(&patch_path) {
                if let Ok(spec) = serde_json::from_str::<PatchSpec>(&text) {
                    if is_nostalgia_patch(&spec) {
                        return true;
                    }
                }
            }
        }
    }
    false
}

pub fn list_releases(bundle_root: &Path) -> Result<Vec<ReleaseInfo>, String> {
    let rel_root = bundle_root.join("releases");
    let entries = fs::read_dir(&rel_root)
        .map_err(|_| format!("未在 {} 找到 releases 目录", bundle_root.display()))?;

    let mut list: Vec<(String, ReleaseInfo)> = Vec::new();
    for entry in entries.flatten() {
        let dir = entry.path();
        let patch_path = dir.join("patch.json");
        if !patch_path.is_file() {
            continue;
        }
        let id = entry.file_name().to_string_lossy().to_string();
        let text = match fs::read_to_string(&patch_path) {
            Ok(t) => t,
            Err(_) => continue,
        };
        let spec: PatchSpec = match serde_json::from_str(&text) {
            Ok(s) => s,
            Err(_) => continue,
        };
        if !is_nostalgia_patch(&spec) {
            continue;
        }
        let has_om3mod = CARD_SYSTEM_FILES.iter().any(|f| dir.join(f).is_file())
            || FILM_DEFAULT_FILES.iter().any(|f| dir.join(f).is_file());
        list.push((
            id.clone(),
            ReleaseInfo {
                id,
                name: spec.name,
                version: spec.version,
                description: spec.description,
                stock_file: spec.stock_file,
                stock_size: spec.stock_size,
                has_om3mod,
                dir: dir.to_string_lossy().to_string(),
            },
        ));
    }

    list.sort_by(|a, b| {
        let ka = version_key(&a.0);
        let kb = version_key(&b.0);
        kb.cmp(&ka).then_with(|| Ordering::Equal)
    });

    Ok(list.into_iter().map(|(_, info)| info).collect())
}

pub fn find_local_stock(bundle_root: Option<&Path>) -> Option<PathBuf> {
    let mut dirs = vec![persistent_work_dir(bundle_root)];
    if let Ok(exe) = std::env::current_exe() {
        if let Some(d) = exe.parent() {
            dirs.push(d.to_path_buf());
        }
    }
    if let Some(root) = bundle_root {
        dirs.push(root.to_path_buf());
        dirs.push(root.join("firmware"));
        dirs.push(root.join("restore"));
    }
    if let Ok(cwd) = std::env::current_dir() {
        dirs.push(cwd);
    }
    if let Ok(profile) = std::env::var("USERPROFILE") {
        dirs.push(PathBuf::from(&profile).join("Downloads"));
        dirs.push(PathBuf::from(&profile).join("Desktop"));
    } else if let Ok(home) = std::env::var("HOME") {
        dirs.push(PathBuf::from(&home).join("Downloads"));
    }

    for d in dirs {
        for name in STOCK_NAMES {
            let p = d.join(name);
            if p.is_file() {
                return Some(p);
            }
        }
    }
    None
}

pub fn write_sd_output(
    bundle_root: &Path,
    release_id: &str,
    is_newest: bool,
    patch: &PatchSpec,
    pkg: &[u8],
    raw: &[u8],
    target_dir: &Path,
    is_sd_card: bool,
) -> Result<WriteReport, String> {
    let rdir = bundle_root.join("releases").join(release_id);

    for (name, expected) in &patch.system_sha256 {
        if !CARD_SYSTEM_FILES.contains(&name.as_str()) {
            return Err(format!("不支持的系统文件 {name}"));
        }
        let bytes = fs::read(rdir.join(name)).map_err(|e| format!("读取 {name} 失败，{e}"))?;
        if sha256_hex(&bytes) != *expected {
            return Err(format!("{name} 校验失败，请重新解压完整固件包"));
        }
    }

    // Keep the same personal profile policy as patch.py.
    let card_standard = bundle_root.join("card").join("standard");
    let template_dir = if !is_newest || !card_standard.is_dir() || !rdir.join("CURVES.BIN").is_file()
    {
        rdir.clone()
    } else {
        card_standard
    };

    let om3mod_dir = target_dir.join("OM3MOD");
    let has_existing_profiles = EXISTING_PROFILE_FILES
        .iter()
        .any(|name| om3mod_dir.join(name).exists());

    let film_files: Vec<String> = if has_existing_profiles {
        Vec::new()
    } else {
        let mut files: Vec<String> = FILM_DEFAULT_FILES
            .iter()
            .filter(|name| template_dir.join(name).is_file())
            .map(|name| (*name).to_string())
            .collect();
        if let Ok(entries) = fs::read_dir(&template_dir) {
            let mut phys: Vec<String> = entries
                .flatten()
                .filter(|e| e.path().is_file())
                .map(|e| e.file_name().to_string_lossy().to_string())
                .filter(|name| is_physical_slot_file(name))
                .collect();
            phys.sort();
            files.extend(phys);
        }
        files
    };

    let card_files: Vec<&str> = CARD_SYSTEM_FILES
        .iter()
        .copied()
        .filter(|name| rdir.join(name).is_file())
        .collect();

    let dcolymp_dir = target_dir.join("DCOLYMP");
    fs::create_dir_all(&dcolymp_dir)
        .map_err(|e| format!("创建 DCOLYMP 目录失败：{e}"))?;
    fs::write(dcolymp_dir.join("E1479999.BIN"), pkg)
        .map_err(|e| format!("写入 DCOLYMP/E1479999.BIN 失败：{e}"))?;

    let mut written_om3mod = Vec::new();
    if !card_files.is_empty() || !film_files.is_empty() {
        fs::create_dir_all(&om3mod_dir)
            .map_err(|e| format!("创建 OM3MOD 目录失败：{e}"))?;
        for name in &card_files {
            fs::copy(rdir.join(name), om3mod_dir.join(name))
                .map_err(|e| format!("复制 OM3MOD/{name} 失败：{e}"))?;
            written_om3mod.push((*name).to_string());
        }
        for name in &film_files {
            fs::copy(template_dir.join(name), om3mod_dir.join(name))
                .map_err(|e| format!("复制 OM3MOD/{name} 失败：{e}"))?;
            written_om3mod.push(name.clone());
        }
    }

    // Keep restore/E1479999.BIN safely on PC when writing directly to an SD card
    // (next to the bundle dir or Spectra exe if extracted from a .zip in temp),
    // or inside target_dir/restore when generating a local folder.
    let restore_dir = if is_sd_card {
        persistent_work_dir(Some(bundle_root)).join("restore")
    } else {
        target_dir.join("restore")
    };
    fs::create_dir_all(&restore_dir)
        .map_err(|e| format!("创建 restore 备份目录失败：{e}"))?;
    let restore_file = restore_dir.join("E1479999.BIN");
    fs::write(&restore_file, raw)
        .map_err(|e| format!("写入原厂恢复固件失败：{e}"))?;

    if !is_sd_card {
        let _ = fs::write(
            target_dir.join("VERSION.txt"),
            format!("{} {}\n", patch.name, patch.version),
        );
    }

    Ok(WriteReport {
        version: patch.version.clone(),
        target_dir: target_dir.to_string_lossy().to_string(),
        restore_path: restore_file.to_string_lossy().to_string(),
        preserved_user_profiles: has_existing_profiles,
        written_om3mod_files: written_om3mod,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn encode_decode_roundtrip() {
        let sample: Vec<u8> = (0u8..=255).collect();
        let enc = encode(&sample);
        assert_ne!(enc, sample);
        assert_eq!(decode(&enc), sample);
    }

    #[test]
    fn version_sorting_matches_patch_py() {
        let mut versions = vec!["v0.28", "v0.28-alpha", "v0.40.2", "v0.40.1", "v0.29.1"];
        versions.sort_by(|a, b| version_key(b).cmp(&version_key(a)));
        assert_eq!(
            versions,
            vec!["v0.40.2", "v0.40.1", "v0.29.1", "v0.28", "v0.28-alpha"]
        );
    }

    #[test]
    #[ignore = "requires OM3_KIT and OM3_STOCK from a local release build"]
    fn install_release_kit() {
        #[cfg(feature = "portable")]
        let (root, _) = embedded_bundle().unwrap();
        #[cfg(not(feature = "portable"))]
        let (root, _) = resolve_bundle_path(&PathBuf::from(std::env::var_os("OM3_KIT").unwrap())).unwrap();
        let releases = list_releases(&root).unwrap();
        assert_eq!(releases.len(), 1);
        let id = &releases[0].id;
        let dir = root.join("releases").join(id);
        let patch: PatchSpec = serde_json::from_slice(&fs::read(dir.join("patch.json")).unwrap()).unwrap();
        let raw = fs::read(std::env::var_os("OM3_STOCK").unwrap()).unwrap();
        let pkg = apply_patch(&raw, &patch).unwrap();
        let out = std::env::temp_dir().join(format!("om3-kit-{}", std::process::id()));
        fs::create_dir(&out).unwrap();
        let report = write_sd_output(&root, id, true, &patch, &pkg, &raw, &out, false).unwrap();
        assert_eq!(report.version, patch.version);
        assert_eq!(sha256_hex(&fs::read(out.join("DCOLYMP/E1479999.BIN")).unwrap()), patch.result_sha256);
        assert_eq!(sha256_hex(&fs::read(out.join("restore/E1479999.BIN")).unwrap()), patch.stock_sha256);
        assert_eq!(patch.system_sha256.len(), CARD_SYSTEM_FILES.len());
        for name in CARD_SYSTEM_FILES {
            let file = fs::read(out.join("OM3MOD").join(name)).unwrap();
            assert_eq!(sha256_hex(&file), patch.system_sha256[name]);
        }
        fs::remove_dir_all(out).unwrap();
    }

    #[test]
    fn resolve_bundle_zip_and_nested_dir() {
        use std::io::Write;
        let tmp = std::env::temp_dir().join(format!(
            "nostalgia-zip-test-{}",
            std::process::id()
        ));
        let _ = fs::remove_dir_all(&tmp);
        fs::create_dir_all(&tmp).unwrap();

        let patch_json = r#"{
            "name": "Nostalgia 怀旧",
            "version": "v0.6.2",
            "description": "test",
            "stock_file": "OLY_E_147_1100_0000_0000.BIN",
            "stock_sha256": "00",
            "stock_size": 16,
            "main_sha256_before": "00",
            "main_sha256_after": "00",
            "result_sha256": "00",
            "main_base": "0x60021020",
            "runs": []
        }"#;

        // Existing kits have no manifest. A new kit must pair its module with its body.
        let mut spec: PatchSpec = serde_json::from_str(patch_json).unwrap();
        assert!(spec.system_sha256.is_empty());
        let module = "AIRDROP.DAT";
        spec.system_sha256.insert(module.into(), sha256_hex(b"new"));
        let target = tmp.join("card-test");
        let kit = tmp.join("kit/releases/beta");
        fs::create_dir_all(&kit).unwrap();
        let install = || write_sd_output(&tmp.join("kit"), "beta", true, &spec, b"body", b"stock", &target, false);
        assert!(install().is_err());
        fs::write(kit.join(module), b"bad").unwrap();
        assert!(install().is_err());
        assert!(!target.exists());
        fs::write(kit.join(module), b"new").unwrap();
        fs::write(kit.join("LOOKS.BIN"), b"default").unwrap();
        install().unwrap();
        let card = target.join("OM3MOD");
        assert_eq!(fs::read(card.join("LOOKS.BIN")).unwrap(), b"default");
        fs::write(card.join("LOOKS.BIN"), b"mine").unwrap();
        fs::write(card.join(module), b"old").unwrap();
        assert!(install().unwrap().preserved_user_profiles);
        assert_eq!(fs::read(card.join("LOOKS.BIN")).unwrap(), b"mine");
        assert_eq!(fs::read(card.join(module)).unwrap(), b"new");

        let zip_path = tmp.join("nostalgia-v0.6.2.zip");
        {
            let f = fs::File::create(&zip_path).unwrap();
            let mut zw = zip::ZipWriter::new(f);
            let opts = zip::write::SimpleFileOptions::default()
                .compression_method(zip::CompressionMethod::Deflated);
            zw.start_file("nostalgia-v0.6.2/releases/v0.6.2/patch.json", opts)
                .unwrap();
            zw.write_all(patch_json.as_bytes()).unwrap();
            zw.start_file("nostalgia-v0.6.2/releases/v0.6.2/GUIDES.BIN", opts)
                .unwrap();
            zw.write_all(b"test").unwrap();
            zw.finish().unwrap();
        }

        let (root, source) = resolve_bundle_path(&zip_path).unwrap();
        assert_eq!(source, zip_path.to_string_lossy());
        assert!(is_temp_kit_path(&root));
        let rels = list_releases(&root).unwrap();
        assert_eq!(rels.len(), 1);
        assert_eq!(rels[0].id, "v0.6.2");
        assert!(rels[0].has_om3mod);

        // Also test nested wrapper directory resolution
        let outer = tmp.join("extracted-outer");
        let inner = outer.join("nostalgia-v0.6.2").join("releases").join("v0.6.2");
        fs::create_dir_all(&inner).unwrap();
        fs::write(inner.join("patch.json"), patch_json).unwrap();
        let (dir_root, _) = resolve_bundle_path(&outer).unwrap();
        assert_eq!(dir_root, outer.join("nostalgia-v0.6.2"));

        let _ = fs::remove_dir_all(&tmp);
    }
}
