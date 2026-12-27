//! Worker half of the optional `<owner>.space.json`: up to 1024 stereo points of the newest
//! 80 ms, so that Kirin OS can draw SPACE as the plugin does. It exists only while Kirin OS
//! keeps `<owner>.space.ask` current; without it no sample is kept and no file is written.
//! Whether the plugin window is open, and on which page, does not matter.
use super::super::mix_display::base64;
use crate::meter_session::space_tap::{
    ASK_CHECK_PERIOD, ASK_MAX_AGE, ASK_MAX_AHEAD, ASK_SUFFIX, FILE_SUFFIX, FRAME_MAX_AGE,
    MAX_POINTS, MAX_WIRE_BYTES, WINDOW_MS, WRITE_PERIOD,
};
use crate::meter_session::MeterSessionPublication;
use std::path::{Path, PathBuf};
use std::sync::Weak;
use std::time::{Duration, Instant, SystemTime};

/// The meter of the current route. Weak: this display file never keeps an engine alive.
pub(super) type Source = Weak<MeterSessionPublication>;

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
    space: Points,
}

#[derive(serde::Serialize)]
struct Points {
    window_ms: u32,
    /// Largest |x| or |y| of these points; 1.0 is 0 dBFS.
    full: f32,
    /// Base64 of int8 (x, y) pairs, each `value / full * 127`.
    points: String,
}

/// The one rule that opens SPACE: Kirin OS touched its ask file just now. A link or anything
/// but a plain file counts as absent, and the content is never read.
fn asked(marker: &Path, wall: SystemTime) -> bool {
    let path = marker.with_extension(&ASK_SUFFIX[1..]);
    let Ok(meta) = std::fs::symlink_metadata(path) else {
        return false;
    };
    let Ok(modified) = meta.modified() else {
        return false;
    };
    meta.is_file()
        && match wall.duration_since(modified) {
            Ok(age) => age <= ASK_MAX_AGE,
            Err(ahead) => ahead.duration() <= ASK_MAX_AHEAD,
        }
}

/// x = -(L-R)/2 and y = (L+R)/2, the axes of the plugin's figure. `None` for digital silence.
fn encode(pairs: &[[f32; 2]]) -> Option<(f32, String)> {
    let axes = |[l, r]: [f32; 2]| [r * 0.5 - l * 0.5, l * 0.5 + r * 0.5];
    let full = pairs.iter().fold(0.0_f32, |full, &pair| {
        let [x, y] = axes(pair);
        full.max(x.abs()).max(y.abs())
    });
    if !(full.is_finite() && full > 0.0) {
        return None;
    }
    let mut points = [[0_u8; 2]; MAX_POINTS];
    for (out, &pair) in points.iter_mut().zip(pairs) {
        *out = axes(pair).map(|v| (v / full * 127.0).round().clamp(-127.0, 127.0) as i8 as u8);
    }
    Some((full, base64(points[..pairs.len()].as_flattened())))
}

pub(super) struct Writer {
    seq: u64,
    written: Option<(PathBuf, u64)>,
    due: Option<Instant>,
    /// Marker, time and answer of the last look at the ask file.
    looked: Option<(PathBuf, Instant, bool)>,
    collecting: Option<Source>,
    pairs: Box<[[f32; 2]; MAX_POINTS]>,
}

impl Default for Writer {
    fn default() -> Self {
        Self {
            seq: 0,
            written: None,
            due: None,
            looked: None,
            collecting: None,
            pairs: Box::new([[0.0; 2]; MAX_POINTS]),
        }
    }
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
        let Some((target, meter)) = target.and_then(|t| t.source.upgrade().map(|m| (t, m))) else {
            return self.stop();
        };
        let path = target.marker.with_extension(&FILE_SUFFIX[1..]);
        if self.written.as_ref().is_some_and(|(old, _)| *old != path) {
            self.withdraw();
        }
        let answer = match &self.looked {
            Some((marker, at, answer))
                if marker == target.marker
                    && now.saturating_duration_since(*at) < ASK_CHECK_PERIOD =>
            {
                *answer
            }
            _ => {
                let answer = asked(target.marker, wall);
                self.looked = Some((target.marker.to_owned(), now, answer));
                answer
            }
        };
        if !answer {
            return self.release();
        }
        meter.space.set_wanted(true);
        self.collecting = Some(target.source.clone());
        if !allowed() {
            // Nothing heard while publishing was forbidden may be shown afterwards.
            meter.space.clear();
            return self.withdraw();
        }
        let fresh = |at: Instant| now.saturating_duration_since(at) < FRAME_MAX_AGE;
        let Some((newest, _)) = meter.space.newest().filter(|(_, at)| fresh(*at)) else {
            return self.withdraw();
        };
        let same = self.written.as_ref().is_some_and(|(_, old)| *old == newest);
        if same || self.due.is_some_and(|due| now < due) {
            return;
        }
        let Some((count, input, at)) = meter.space.take(&mut self.pairs) else {
            return self.withdraw();
        };
        let written = (|| {
            let (full, points) = encode(&self.pairs[..count])?;
            let age = now.saturating_duration_since(at);
            let wire = Wire {
                v: 1,
                owner: target.owner.to_string(),
                seq: self.seq.checked_add(1)?,
                sampled_at_ms: sampled_at_ms(wall, age)?,
                space: Points {
                    window_ms: WINDOW_MS,
                    full,
                    points,
                },
            };
            let bytes = serde_json::to_vec(&wire).ok()?;
            if bytes.len() > MAX_WIRE_BYTES {
                return None;
            }
            crate::atomic_file::write_bytes_atomic_if(&path, &bytes, || allowed() && owned())
                .ok()?;
            Some(wire.seq)
        })();
        self.due = Some(now + WRITE_PERIOD);
        match written {
            Some(seq) => {
                self.seq = seq;
                self.written = Some((path, input));
            }
            // Silence, a refused write or a lost lease: an older picture does not stay.
            None => self.withdraw(),
        }
    }

    fn release(&mut self) {
        if let Some(meter) = self.collecting.take().and_then(|source| source.upgrade()) {
            meter.space.set_wanted(false);
        }
        self.withdraw();
    }

    /// Somebody asks for the points.
    pub(super) fn live(&self) -> bool {
        self.collecting.is_some()
    }

    /// No route: forget the last answer too, so a new route looks at once.
    pub(super) fn stop(&mut self) {
        self.looked = None;
        self.release();
    }

    fn withdraw(&mut self) {
        if let Some((path, _)) = self.written.take() {
            let _ = std::fs::remove_file(path);
        }
    }
}

impl Drop for Writer {
    fn drop(&mut self) {
        self.release();
    }
}

fn sampled_at_ms(wall: SystemTime, age: Duration) -> Option<u64> {
    super::super::meter_display::unix_ms(wall.checked_sub(age)?)
}

#[cfg(test)]
#[path = "fast_space_tests.rs"]
mod tests;
