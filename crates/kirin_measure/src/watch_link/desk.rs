//! Where one tick of the Watch writer goes: the bus file, the instance's own file, both, or
//! nowhere. Reading and serialising a snapshot ten times a second for nobody was most of what
//! many instances cost, so a tick that has no reader does not start.
use super::{
    fast_vu::{PostReceipt, Sidecar},
    writer::Writer,
    WatchMetadata,
};
use crate::watch_snapshot_lease::watch_bus::{
    peer::{Kind, Slot},
    seat, Demand, Detail, Role, Seat,
};
use crate::SignalState;
use std::path::{Path, PathBuf};
use std::sync::atomic::Ordering;
use std::time::{Duration, Instant};

/// Alone, the file is what an older Kirin OS shows, five times a second.
const FILE_PERIOD: Duration = Duration::from_millis(200);
/// Beside a read bus it only proves to other Hyphas that this instance is here.
const FILE_BESIDE_BUS: Duration = Duration::from_secs(1);
/// More instances of one role than this, and nobody looking: the file says the same as beside a
/// bus. A change of the signal state or of the window still writes at once.
const FEW: usize = 16;
const COUNT_PERIOD: Duration = Duration::from_secs(1);
const FULL_PERIOD: Duration = Duration::from_millis(200);
const SLIM_PERIOD: Duration = Duration::from_millis(500);
/// The caller ticks every 100 ms, give or take. A period ends on the nearest tick.
const SLACK: Duration = Duration::from_millis(40);
/// A tick this soon after another one is a rung edge, not the timer.
const EDGE: Duration = Duration::from_millis(60);
const SEAT_RETRY: Duration = Duration::from_secs(5);

#[derive(Default)]
pub(super) struct Desk {
    /// Watch file and lease owner this desk works for.
    place: Option<(PathBuf, String)>,
    seat: Option<Seat>,
    seated: Option<Instant>,
    demand: Option<Demand>,
    peer: Slot,
    ticked: Option<Instant>,
    signal: Option<SignalState>,
    detail: Option<Detail>,
    shown: Option<Shown>,
    rung: bool,
    counted: Option<Instant>,
    crowd: bool,
    file_at: Option<Instant>,
    bus_at: Option<Instant>,
    file_due: bool,
    bus_due: bool,
}

/// What the reader shows of the window itself: BLIND, whether it is open, and its page.
type Shown = (bool, bool, Option<super::WatchView>);

fn passed(at: Option<Instant>, period: Duration, now: Instant) -> bool {
    at.is_none_or(|at| now.saturating_duration_since(at) + SLACK >= period)
}

impl Desk {
    /// BLIND hides values and a page answers a press: neither waits for the next period.
    pub(super) fn shows(&mut self, now: Shown) {
        self.rung |= self.shown != Some(now);
        self.shown = Some(now);
    }

    /// False: nobody needs this tick. The caller then only keeps the needle's route alive.
    pub(super) fn tick(
        &mut self,
        (path, owner, post): (&Path, &str, bool),
        legacy: &str,
        (signal, open): (SignalState, bool),
        now: Instant,
    ) -> bool {
        if !self
            .place
            .as_ref()
            .is_some_and(|(p, o)| p == path && o == owner)
        {
            *self = Self::default();
            self.place = Some((path.to_owned(), owner.to_owned()));
        }
        if self.seat.is_none() && passed(self.seated, SEAT_RETRY, now) {
            self.seated = Some(now);
            let role = if post { Role::Post } else { Role::Pre };
            self.seat = seat(path, owner, role);
            self.demand = self.seat.as_ref().map(Seat::demand);
        }
        // A POST reads its PRE ten times a second, looked at or not.
        let handed = !post && self.peer.put(path, Kind::Snapshot, legacy.as_bytes());
        // Kirin OS overlays the curves of every track whose Hypha window is open.
        let detail = self.demand.as_ref().and_then(Demand::snapshot);
        let detail = detail.map(|detail| if open { Detail::Full } else { detail });
        let edge = std::mem::take(&mut self.rung)
            || self
                .ticked
                .is_none_or(|at| now.saturating_duration_since(at) < EDGE)
            || self.signal != Some(signal)
            || self.detail != detail;
        self.ticked = Some(now);
        self.signal = Some(signal);
        self.detail = detail;
        self.bus_due = detail.is_some_and(|detail| {
            let period = match detail {
                Detail::Full => FULL_PERIOD,
                Detail::Slim => SLIM_PERIOD,
            };
            edge || passed(self.bus_at, period, now)
        });
        if passed(self.counted, COUNT_PERIOD, now) {
            self.counted = Some(now);
            self.crowd = self.demand.as_ref().is_some_and(|d| d.seated() > FEW);
        }
        let period = match (post || handed, detail) {
            (false, _) => Duration::ZERO,
            // A POST of an older version in the same DAW takes its difference from the PRE's file.
            (true, Some(_)) if !post && !self.crowd => FILE_PERIOD,
            (true, None) if !self.crowd => FILE_PERIOD,
            (true, _) => FILE_BESIDE_BUS,
        };
        self.file_due = edge || passed(self.file_at, period, now);
        self.bus_due || self.file_due
    }

    /// Too many instances for everything: no curves, points or reference rows in this one.
    pub(super) fn slim(&self) -> bool {
        self.detail == Some(Detail::Slim)
    }

    /// Send the finished text where it is due. `file` replaces the instance's own file.
    pub(super) fn send(
        &mut self,
        bytes: &[u8],
        now: Instant,
        file: impl FnOnce() -> std::io::Result<()>,
    ) -> std::io::Result<()> {
        let mut on_bus = false;
        if self.bus_due {
            on_bus = self.seat.as_ref().is_some_and(|seat| seat.snapshot(bytes));
            self.bus_at = on_bus.then_some(now);
        }
        if self.file_due || !on_bus {
            self.file_at = None;
            file()?;
            self.file_at = Some(now);
        }
        Ok(())
    }

    pub(super) fn bind(&self, needle: &Sidecar) {
        if let Some((seat, source)) = self.seat.as_ref().zip(needle.source()) {
            seat.needles_from(source);
        }
    }

    /// Its folder held the file this owner wrote last; a failed write asks for it again.
    pub(super) fn settled(&self, path: &Path) -> bool {
        self.file_at.is_some() && self.place.as_ref().is_some_and(|(p, _)| p == path)
    }

    pub(super) fn demand(&self) -> Option<Demand> {
        self.demand.clone()
    }

    #[cfg(test)]
    pub(super) fn seat(&self) -> Option<&Seat> {
        self.seat.as_ref()
    }
}

impl Writer {
    pub(super) fn save(
        &mut self,
        meta: &WatchMetadata,
        path: &Path,
        bytes: &[u8],
        receipt: Option<PostReceipt>,
        now: Instant,
    ) -> std::io::Result<()> {
        let Self { desk, fast_vu, .. } = self;
        let saved = desk.send(bytes, now, || match receipt {
            Some(receipt) => fast_vu.write_post(meta, path, bytes, receipt),
            None => crate::atomic_file::write_bytes_atomic(path, bytes),
        });
        fast_vu.follow(desk.demand());
        saved
    }
}

impl super::LocalWatchDisplay {
    /// Its folder is known to be there: ten looks a second for it are not needed.
    pub(crate) fn settled(&self, path: &Path) -> bool {
        self.writer
            .try_lock()
            .is_ok_and(|writer| writer.desk.settled(path))
    }

    /// One tick of the admitted writer: publish, or keep the needle going and return.
    pub(super) fn due(
        &self,
        place: (&Path, &str, bool),
        legacy: &str,
        signal: SignalState,
        now: Instant,
    ) -> bool {
        // A busy writer answers as it did before: the render below reports it.
        let Ok(mut writer) = self.writer.try_lock() else {
            return true;
        };
        // The row as it is now; the writer's own copy is the one it wrote last. The lock ends here.
        let shown = {
            let current = self.metadata.inner.try_lock().ok();
            let row = current.as_deref().unwrap_or(&writer.metadata);
            let blind = row.blind || self.metadata.blind_barrier.load(Ordering::Acquire);
            (
                blind,
                row.opened.is_some_and(|window| window != 0),
                row.view,
            )
        };
        let open = shown.1;
        writer.desk.shows(shown);
        let due = writer.desk.tick(place, legacy, (signal, open), now);
        if !due {
            writer.fast_vu.touch(now);
        }
        due
    }
}

// Normal legacy packets remain byte-identical. The extension limit also applies to
// fallback, where an exceptionally long editable name must not make the file oversized.
pub(super) fn bounded_watch_legacy(legacy: String) -> std::io::Result<String> {
    use std::io::{Error, ErrorKind};
    if legacy.len() <= super::MAX_WATCH_BYTES {
        return Ok(legacy);
    }
    let mut root = serde_json::from_str::<serde_json::Value>(&legacy)
        .map_err(|_| Error::new(ErrorKind::InvalidData, "invalid oversized Watch snapshot"))?;
    if let Some(object) = root.as_object_mut() {
        for label in ["name", "pair_pre_name"] {
            if let Some(value) = object.get_mut(label).filter(|value| value.is_string()) {
                *value = serde_json::Value::String(String::new());
            }
        }
    }
    let bytes = serde_json::to_string(&root)
        .map_err(|_| Error::new(ErrorKind::InvalidData, "invalid Watch snapshot"))?;
    if bytes.len() > super::MAX_WATCH_BYTES {
        return Err(Error::new(
            ErrorKind::InvalidData,
            "Watch snapshot exceeds byte limit",
        ));
    }
    Ok(bytes)
}

#[cfg(test)]
#[path = "desk_tests.rs"]
mod tests;
