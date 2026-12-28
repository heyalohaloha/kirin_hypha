//! The DAW and what it plays come before what Hypha measures.
//!
//! With many instances on a small Windows PC the measurement can ask for more than the machine
//! has. At the same priority the DAW's window, the desktop and even the remote shell then waited
//! for minutes. One step lower, the measurement takes what is left. When that is too little its
//! ring overflows and the gap is told as before. The needle is made in the audio callback and
//! goes over its own thread, so it does not wait here.

/// For the calling thread only: a measurement or a file writer, never the audio callback.
pub(crate) fn let_the_host_run_first() {
    #[cfg(windows)]
    {
        use windows_sys::Win32::System::Threading::{
            GetCurrentThread, SetThreadPriority, THREAD_PRIORITY_BELOW_NORMAL,
        };
        // SAFETY: a pseudo handle of this thread; a refusal keeps its priority.
        unsafe {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        }
    }
}

/// `thread::spawn` for a worker that reads and writes this instance's files.
pub(crate) fn spawn<F>(body: F) -> std::thread::JoinHandle<()>
where
    F: FnOnce() + Send + 'static,
{
    std::thread::spawn(move || {
        let_the_host_run_first();
        body()
    })
}

#[cfg(all(test, windows))]
mod tests {
    #[test]
    fn a_measurement_thread_runs_after_the_host() {
        use windows_sys::Win32::System::Threading::{
            GetCurrentThread, GetThreadPriority, THREAD_PRIORITY_BELOW_NORMAL,
        };
        let own = || unsafe { GetThreadPriority(GetCurrentThread()) };
        let before = own();
        let seen = crate::engine::denormal_flush::spawn_measurement_thread(own).join();
        assert_eq!(seen.unwrap(), THREAD_PRIORITY_BELOW_NORMAL);
        assert_eq!(own(), before);
    }
}
