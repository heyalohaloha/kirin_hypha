//! 持ち主の process が居るか、いつ起きたか。掃除の判断だけに使う。

use std::time::SystemTime;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) enum ProcessState {
    Gone,
    /// 居る、または調べられない。起きた時刻が分かれば添える。
    Alive(Option<SystemTime>),
}

#[cfg(target_os = "macos")]
pub(crate) fn process_state(pid: u32) -> ProcessState {
    if pid == 0 || pid > i32::MAX as u32 {
        return ProcessState::Alive(None);
    }
    // SAFETY: signal 0 は何も送らず、存在だけを調べる。
    if unsafe { libc::kill(pid as i32, 0) } != 0
        && std::io::Error::last_os_error().raw_os_error() == Some(libc::ESRCH)
    {
        return ProcessState::Gone;
    }
    // SAFETY: 全 field が整数と配列の C struct。
    let mut info: libc::proc_bsdinfo = unsafe { std::mem::zeroed() };
    let size = std::mem::size_of::<libc::proc_bsdinfo>() as libc::c_int;
    // SAFETY: `info` は `size` byte の書込先。kernel はそれを超えて書かない。
    let written = unsafe {
        libc::proc_pidinfo(
            pid as i32,
            libc::PROC_PIDTBSDINFO,
            0,
            (&mut info as *mut libc::proc_bsdinfo).cast(),
            size,
        )
    };
    ProcessState::Alive((written == size).then(|| {
        SystemTime::UNIX_EPOCH
            + std::time::Duration::new(info.pbi_start_tvsec, info.pbi_start_tvusec as u32 * 1000)
    }))
}

#[cfg(windows)]
pub(crate) fn process_state(pid: u32) -> ProcessState {
    use windows_sys::Win32::Foundation::{
        CloseHandle, GetLastError, ERROR_INVALID_PARAMETER, FILETIME, STILL_ACTIVE,
    };
    use windows_sys::Win32::System::Threading::{
        GetExitCodeProcess, GetProcessTimes, OpenProcess, PROCESS_QUERY_LIMITED_INFORMATION,
    };

    // FILETIME は 1601-01-01 からの 100ns。
    const UNIX_EPOCH_AS_FILETIME: u64 = 116_444_736_000_000_000;

    if pid == 0 {
        return ProcessState::Alive(None);
    }
    // SAFETY: 読み取りの問い合わせだけの handle を開き、この関数の中で閉じる。
    unsafe {
        let handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, 0, pid);
        if handle.is_null() {
            return if GetLastError() == ERROR_INVALID_PARAMETER {
                ProcessState::Gone
            } else {
                ProcessState::Alive(None)
            };
        }
        let mut exit_code = 0u32;
        let exited =
            GetExitCodeProcess(handle, &mut exit_code) != 0 && exit_code != STILL_ACTIVE as u32;
        let zero = FILETIME {
            dwLowDateTime: 0,
            dwHighDateTime: 0,
        };
        let (mut created, mut exit, mut kernel, mut user) = (zero, zero, zero, zero);
        let timed = GetProcessTimes(handle, &mut created, &mut exit, &mut kernel, &mut user) != 0;
        CloseHandle(handle);
        if exited {
            return ProcessState::Gone;
        }
        let ticks = (u64::from(created.dwHighDateTime) << 32) | u64::from(created.dwLowDateTime);
        ProcessState::Alive(
            timed
                .then(|| ticks.checked_sub(UNIX_EPOCH_AS_FILETIME))
                .flatten()
                .map(|since| SystemTime::UNIX_EPOCH + std::time::Duration::from_nanos(since * 100)),
        )
    }
}

/// 出荷しない OS では、居るかどうかを言わない（何も消さない側）。
#[cfg(not(any(windows, target_os = "macos")))]
pub(crate) fn process_state(_pid: u32) -> ProcessState {
    ProcessState::Alive(None)
}
