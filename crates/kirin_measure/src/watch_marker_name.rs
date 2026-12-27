//! 持っている file に、まだ名が 1 つでもあるか。path を開かずに、消された印を見分ける。
use std::fs::File;

/// `None`：分からない。呼ぶ側は path を見る。
#[cfg(unix)]
pub(super) fn has_name(file: &File) -> Option<bool> {
    use std::os::unix::fs::MetadataExt;
    file.metadata().ok().map(|metadata| metadata.nlink() != 0)
}

#[cfg(windows)]
pub(super) fn has_name(file: &File) -> Option<bool> {
    use std::os::windows::io::AsRawHandle;
    use windows_sys::Win32::Storage::FileSystem::{
        GetFileInformationByHandle, BY_HANDLE_FILE_INFORMATION,
    };
    let mut info: BY_HANDLE_FILE_INFORMATION = unsafe { std::mem::zeroed() };
    // 消して名が無くなった file も、消すのを待っている file も、link の数は 0。
    (unsafe { GetFileInformationByHandle(file.as_raw_handle(), &mut info) } != 0)
        .then_some(info.nNumberOfLinks != 0)
}

#[cfg(not(any(unix, windows)))]
pub(super) fn has_name(_file: &File) -> Option<bool> {
    None
}
