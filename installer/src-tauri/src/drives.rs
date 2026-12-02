use serde::Serialize;
use std::path::Path;

#[derive(Debug, Clone, Serialize)]
pub struct DriveInfo {
    pub path: String,
    pub label: String,
    pub total_bytes: u64,
    pub free_bytes: u64,
    pub has_om3mod: bool,
    pub has_dcim: bool,
}

#[cfg(windows)]
pub fn list_removable_drives() -> Vec<DriveInfo> {
    use std::ffi::OsStr;
    use std::os::windows::ffi::OsStrExt;
    use windows_sys::Win32::Storage::FileSystem::{
        GetDiskFreeSpaceExW, GetDriveTypeW, GetLogicalDrives, GetVolumeInformationW,
    };

    const DRIVE_REMOVABLE: u32 = 2;
    let mask = unsafe { GetLogicalDrives() };
    let mut drives = Vec::new();

    for i in 0..26u8 {
        if (mask & (1u32 << i)) == 0 {
            continue;
        }
        let letter = (b'A' + i) as char;
        let root = format!("{letter}:\\");
        let wide: Vec<u16> = OsStr::new(&root)
            .encode_wide()
            .chain(std::iter::once(0))
            .collect();

        let drive_type = unsafe { GetDriveTypeW(wide.as_ptr()) };
        if drive_type != DRIVE_REMOVABLE {
            continue;
        }

        let mut free_avail: u64 = 0;
        let mut total_bytes: u64 = 0;
        let mut total_free: u64 = 0;
        let ok = unsafe {
            GetDiskFreeSpaceExW(
                wide.as_ptr(),
                &mut free_avail,
                &mut total_bytes,
                &mut total_free,
            )
        };
        if ok == 0 || total_bytes == 0 {
            continue;
        }

        let mut vol_name = [0u16; 261];
        let mut serial: u32 = 0;
        let mut max_comp: u32 = 0;
        let mut flags: u32 = 0;
        let label = unsafe {
            if GetVolumeInformationW(
                wide.as_ptr(),
                vol_name.as_mut_ptr(),
                vol_name.len() as u32,
                &mut serial,
                &mut max_comp,
                &mut flags,
                std::ptr::null_mut(),
                0,
            ) != 0
            {
                let len = vol_name.iter().position(|&c| c == 0).unwrap_or(0);
                String::from_utf16_lossy(&vol_name[..len])
            } else {
                String::new()
            }
        };

        let p = Path::new(&root);
        let has_om3mod = p.join("OM3MOD").is_dir();
        let has_dcim = p.join("DCIM").is_dir();

        drives.push(DriveInfo {
            path: root,
            label: if label.is_empty() {
                "可移动磁盘".to_string()
            } else {
                label
            },
            total_bytes,
            free_bytes: free_avail,
            has_om3mod,
            has_dcim,
        });
    }

    drives
}

#[cfg(not(windows))]
pub fn list_removable_drives() -> Vec<DriveInfo> {
    Vec::new()
}
