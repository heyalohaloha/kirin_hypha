//! Worker half of the optional `<owner>.freq.json`: the newest FREQ spectrum the plugin has
//! already computed, once per computed frame (at most 30 a second). `mix_display` carries the
//! same shape at 5 Hz; a curve redrawn from that alone moves in visible jumps.
use super::super::mix_display::Spectrum;
use crate::spectrum_runtime::{SpectrumRuntime, WatchSpectrumProof};
use std::path::{Path, PathBuf};
use std::sync::Weak;
use std::time::{Duration, Instant, SystemTime};

const MAX_WIRE_BYTES: usize = 2048;

/// The spectrum source of the current route, only while FREQ facts may be shown.
/// Weak: this display file never keeps an analysis engine alive.
pub(super) type Source = Weak<SpectrumRuntime>;

pub(super) struct Target<'a> {
    pub(super) marker: &'a Path,
    pub(super) owner: uuid::Uuid,
    pub(super) source: &'a Source,
}

#[derive(serde::Serialize)]
struct Wire {
    v: u8,
    owner: String,
    seq: u64,
    sampled_at_ms: u64,
    spectrum: Spectrum,
}

#[derive(Default)]
pub(super) struct Writer {
    seq: u64,
    written: Option<(PathBuf, WatchSpectrumProof)>,
}

impl Writer {
    pub(super) fn sync(
        &mut self,
        target: Option<Target<'_>>,
        now: Instant,
        wall: SystemTime,
        allowed: impl Fn() -> bool,
        owned: impl Fn() -> bool,
    ) {
        let Some((target, runtime)) = target.and_then(|t| t.source.upgrade().map(|r| (t, r)))
        else {
            return self.withdraw();
        };
        let path = target.marker.with_extension("freq.json");
        if self.written.as_ref().is_some_and(|(old, _)| *old != path) {
            self.withdraw();
        }
        if !allowed() {
            return self.withdraw();
        }
        let Some((newest, input_end, _)) = runtime.try_watch_spectrum(now, false) else {
            // A read that met the analysis worker keeps the last frame until it is too old.
            return self.retain_only_if_current(&runtime, now);
        };
        if let Some((_, old)) = self.written.as_ref() {
            if *old == newest {
                return;
            }
            if !old.may_retain(newest, now, input_end) {
                self.withdraw();
            }
        }
        let Some((proof, _, Some(frames))) = runtime.try_watch_spectrum(now, true) else {
            return self.retain_only_if_current(&runtime, now);
        };
        let written = (|| {
            let wire = Wire {
                v: 1,
                owner: target.owner.to_string(),
                seq: self.seq.checked_add(1)?,
                sampled_at_ms: sampled_at_ms(wall, proof.age(now)?)?,
                spectrum: Spectrum::from_frames(&frames)?,
            };
            let bytes = serde_json::to_vec(&wire).ok()?;
            if bytes.len() > MAX_WIRE_BYTES {
                return None;
            }
            crate::atomic_file::write_bytes_atomic_if(&path, &bytes, || allowed() && owned())
                .ok()?;
            Some(wire.seq)
        })();
        if let Some(seq) = written {
            self.seq = seq;
            self.written = Some((path, proof));
        } else if owned() {
            self.retain_only_if_current(&runtime, now);
        } else {
            self.withdraw();
        }
    }

    fn retain_only_if_current(&mut self, runtime: &SpectrumRuntime, now: Instant) {
        let current = |old: &WatchSpectrumProof| runtime.watch_spectrum_still_selected(*old, now);
        if !self.written.as_ref().is_some_and(|(_, old)| current(old)) {
            self.withdraw();
        }
    }

    /// A curve is out: the next one comes with the next computed frame.
    pub(super) fn live(&self) -> bool {
        self.written.is_some()
    }

    pub(super) fn withdraw(&mut self) {
        if let Some((path, _)) = self.written.take() {
            let _ = std::fs::remove_file(path);
        }
    }
}

impl Drop for Writer {
    fn drop(&mut self) {
        self.withdraw();
    }
}

fn sampled_at_ms(wall: SystemTime, age: Duration) -> Option<u64> {
    super::super::meter_display::unix_ms(wall.checked_sub(age)?)
}

#[cfg(test)]
#[path = "fast_freq_tests.rs"]
mod tests;
