//! Finite discovery I/O. Every operation is charged before execution; no engine or UI reference.
use std::fs::{self, File, OpenOptions, TryLockError};
use std::io::{self, Read};
use std::path::Path;
use std::time::{Duration, Instant};

pub(crate) const MAX_ENTRIES: usize = 16_384;
pub(crate) const MAX_JSON_FILES: usize = 2_048;
pub(crate) const MAX_TOTAL_BYTES: usize = 16 * 1024 * 1024;
/// Time one scan hands to other threads. On a busy machine each yield waits for the scheduler,
/// so an uncapped scan of a long history spent its 2 s deadline waiting and returned nothing.
const YIELD_ALLOWANCE: Duration = Duration::from_millis(100);

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Stop {
    Limit,
    Cancelled,
    Uncertain,
}
#[derive(Clone, Copy, Debug, Default)]
pub struct Statistics {
    pub entries: usize,
    pub json_files: usize,
    pub bytes: usize,
    pub operations: usize,
    pub batches: usize,
    pub max_batch_entries: usize,
    pub max_batch_operations: usize,
    pub max_batch_bytes: usize,
    pub elapsed_us: u64,
}

pub struct Budget<'a> {
    pub stats: Statistics,
    cancel: &'a dyn Fn() -> bool,
    started: Instant,
    batch: Instant,
    yielded: Duration,
    #[cfg(test)]
    clock: Option<&'a dyn Fn() -> Instant>,
    #[cfg(test)]
    pub(super) pause: Option<&'a dyn Fn()>,
    batch_entries: usize,
    batch_ops: usize,
    batch_bytes: usize,
}
impl<'a> Budget<'a> {
    pub fn new(cancel: &'a dyn Fn() -> bool) -> Self {
        let now = Instant::now();
        Self {
            stats: Statistics::default(),
            cancel,
            started: now,
            batch: now,
            yielded: Duration::ZERO,
            #[cfg(test)]
            clock: None,
            #[cfg(test)]
            pause: None,
            batch_entries: 0,
            batch_ops: 0,
            batch_bytes: 0,
        }
    }
    #[cfg(test)]
    pub(super) fn with_clock(cancel: &'a dyn Fn() -> bool, clock: &'a dyn Fn() -> Instant) -> Self {
        let mut budget = Self::new(cancel);
        let now = clock();
        budget.started = now;
        budget.batch = now;
        budget.clock = Some(clock);
        budget
    }
    fn now(&self) -> Instant {
        #[cfg(test)]
        if let Some(clock) = self.clock {
            return clock();
        }
        Instant::now()
    }
    fn elapsed_since(&self, start: Instant) -> Duration {
        self.now().saturating_duration_since(start)
    }
    pub fn check(&self) -> Result<(), Stop> {
        if (self.cancel)() {
            return Err(Stop::Cancelled);
        }
        let elapsed = self.elapsed_since(self.started);
        if elapsed >= Duration::from_millis(2_000)
            || elapsed.saturating_sub(self.yielded) >= Duration::from_millis(400)
        {
            return Err(Stop::Limit);
        }
        Ok(())
    }
    fn boundary(&mut self, bytes: usize) -> Result<(), Stop> {
        self.check()?;
        if self.batch_entries >= 32
            || self.batch_ops >= 8
            || self.batch_bytes + bytes > 65536
            || self.elapsed_since(self.batch) >= Duration::from_millis(2)
        {
            if self.yielded < YIELD_ALLOWANCE {
                let before = self.now();
                self.pause();
                self.yielded += self.elapsed_since(before);
            }
            self.batch = self.now();
            self.batch_entries = 0;
            self.batch_ops = 0;
            self.batch_bytes = 0;
            self.stats.batches += 1;
            self.check()?;
        }
        Ok(())
    }
    fn pause(&self) {
        #[cfg(test)]
        if let Some(pause) = self.pause {
            return pause();
        }
        std::thread::yield_now();
    }
    pub fn operation<T>(&mut self, f: impl FnOnce() -> io::Result<T>) -> Result<T, Stop> {
        self.boundary(0)?;
        self.batch_ops += 1;
        self.stats.operations += 1;
        self.stats.max_batch_operations = self.stats.max_batch_operations.max(self.batch_ops);
        let result = f().map_err(|_| Stop::Uncertain);
        self.check()?;
        result
    }
    pub fn entry(&mut self) -> Result<(), Stop> {
        if self.stats.entries >= MAX_ENTRIES {
            return Err(Stop::Limit);
        }
        self.boundary(0)?;
        self.stats.entries += 1;
        self.batch_entries += 1;
        self.stats.max_batch_entries = self.stats.max_batch_entries.max(self.batch_entries);
        Ok(())
    }
    pub fn json(&mut self, path: &Path) -> Result<Option<Vec<u8>>, Stop> {
        if self.stats.json_files >= MAX_JSON_FILES {
            return Err(Stop::Limit);
        }
        // Count attempted JSON files too; repeated missing files cannot evade the work bound.
        self.stats.json_files += 1;
        let Some((mut file, metadata)) = self.open_regular(path, false)? else {
            return Ok(None);
        };
        if metadata.len() > 65536 {
            return Err(Stop::Limit);
        }
        let length = metadata.len() as usize;
        if self.stats.bytes + length > MAX_TOTAL_BYTES {
            return Err(Stop::Limit);
        }
        let mut bytes = vec![0; length];
        for chunk in bytes.chunks_mut(8192) {
            self.boundary(chunk.len())?;
            self.batch_ops += 1;
            self.stats.operations += 1;
            self.stats.max_batch_operations = self.stats.max_batch_operations.max(self.batch_ops);
            // Reserve requested bytes even on a short/error read. Counters never understate I/O.
            self.stats.bytes += chunk.len();
            self.batch_bytes += chunk.len();
            self.stats.max_batch_bytes = self.stats.max_batch_bytes.max(self.batch_bytes);
            file.read_exact(chunk).map_err(|_| Stop::Uncertain)?;
            self.check()?;
        }
        let after = self.operation(|| file.metadata())?;
        if metadata.len() != after.len() || metadata.modified().ok() != after.modified().ok() {
            return Err(Stop::Uncertain);
        }
        Ok(Some(bytes))
    }
    pub fn open_existing(&mut self, path: &Path, writable: bool) -> Result<Option<File>, Stop> {
        self.open_regular(path, writable)
            .map(|opened| opened.map(|(file, _)| file))
    }
    fn open_regular(
        &mut self,
        path: &Path,
        writable: bool,
    ) -> Result<Option<(File, fs::Metadata)>, Stop> {
        let before = self.operation(|| match fs::symlink_metadata(path) {
            Ok(value) => Ok(Some(value)),
            Err(error) if error.kind() == io::ErrorKind::NotFound => Ok(None),
            Err(error) => Err(error),
        })?;
        let Some(before) = before else {
            return Ok(None);
        };
        if !before.is_file() {
            return Err(Stop::Uncertain);
        }
        let file = self.operation(|| {
            let mut options = OpenOptions::new();
            options.read(true).write(writable);
            #[cfg(unix)]
            {
                use std::os::unix::fs::OpenOptionsExt;
                options.custom_flags(libc::O_NOFOLLOW | libc::O_NONBLOCK);
            }
            #[cfg(windows)]
            {
                use std::os::windows::fs::OpenOptionsExt;
                use windows_sys::Win32::Storage::FileSystem::FILE_FLAG_OPEN_REPARSE_POINT;
                options.custom_flags(FILE_FLAG_OPEN_REPARSE_POINT);
            }
            options.open(path)
        })?;
        // The menu and sole-candidate decision depend on the opened object,
        // not just a prior check of its pathname. Charge this metadata read.
        let metadata = self.operation(|| file.metadata())?;
        #[cfg(windows)]
        {
            use std::os::windows::fs::MetadataExt;
            use windows_sys::Win32::Storage::FileSystem::FILE_ATTRIBUTE_REPARSE_POINT;
            if metadata.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT != 0 {
                return Err(Stop::Uncertain);
            }
        }
        if !metadata.is_file() {
            return Err(Stop::Uncertain);
        }
        Ok(Some((file, metadata)))
    }
    pub fn locked(&mut self, path: &Path) -> Result<bool, Stop> {
        let Some(file) = self.open_existing(path, true)? else {
            return Ok(false);
        };
        let result = self.operation(|| Ok(file.try_lock()))?;
        match result {
            Err(TryLockError::WouldBlock) => Ok(true),
            Ok(()) => {
                self.operation(|| file.unlock())?;
                Ok(false)
            }
            Err(TryLockError::Error(_)) => Err(Stop::Uncertain),
        }
    }
    pub fn finish(mut self) -> Statistics {
        self.stats.elapsed_us = self
            .elapsed_since(self.started)
            .as_micros()
            .min(u64::MAX as u128) as u64;
        self.stats
    }
}

#[cfg(test)]
mod clock_tests {
    use super::*;
    use std::cell::Cell;

    #[test]
    fn injected_clock_keeps_active_and_wall_deadline_boundaries() {
        assert!(Budget::new(&|| false).clock.is_none());
        let start = Instant::now();
        let elapsed = Cell::new(Duration::ZERO);
        let clock = || start + elapsed.get();
        let mut budget = Budget::with_clock(&|| false, &clock);
        elapsed.set(Duration::from_millis(399));
        assert_eq!(budget.check(), Ok(()));
        elapsed.set(Duration::from_millis(400));
        assert_eq!(budget.check(), Err(Stop::Limit));
        // Model time already yielded; the independent wall limit still applies.
        budget.yielded = Duration::from_millis(1_950);
        elapsed.set(Duration::from_millis(1_999));
        assert_eq!(budget.check(), Ok(()));
        elapsed.set(Duration::from_millis(2_000));
        assert_eq!(budget.check(), Err(Stop::Limit));
    }
}
