//! Bounded, optional Watch read of the existing POST Spectrum publication.
use super::{SnapshotIdentity, SpectrumRuntime};
use crate::channel_layout::SpectrumView;
use crate::spectrum::{AnalysisViewMode, SpectrumFrame};
use crate::spectrum_runtime::AnalysisSelection;
use std::time::{Duration, Instant};

const LIVE_FOR: Duration = Duration::from_millis(250);

#[derive(Clone, Copy, PartialEq, Eq)]
pub(crate) struct WatchSpectrumProof {
    identity: SnapshotIdentity,
    continuity: Option<u64>,
    written_at: Instant,
    frame_end: i64,
    sample_rate: u32,
}

impl WatchSpectrumProof {
    pub(crate) fn age(self, now: Instant) -> Option<Duration> {
        now.checked_duration_since(self.written_at)
    }

    fn is_fresh(self, now: Instant, input_end: i64) -> bool {
        now.checked_duration_since(self.written_at)
            .is_some_and(|age| age < LIVE_FOR)
            && input_end
                .checked_sub(self.frame_end)
                .is_some_and(|lag| (0..=i64::from(self.sample_rate / 4)).contains(&lag))
    }

    /// The currently available frame proves the source is still valid, not that the
    /// older cached bands are themselves fresh against that source's current input.
    pub(crate) fn may_retain(self, newest: Self, now: Instant, input_end: i64) -> bool {
        self.identity == newest.identity
            && self.continuity == newest.continuity
            && self.sample_rate == newest.sample_rate
            && self.frame_end <= newest.frame_end
            && self.is_fresh(now, input_end)
    }
}

pub(crate) struct WatchSpectrumFrames {
    pub(crate) primary: SpectrumFrame,
    pub(crate) side: Option<SpectrumFrame>,
}

impl SpectrumRuntime {
    /// A missed read (the analysis worker held its slot) is not a closed or changed view.
    pub(crate) fn watch_spectrum_still_selected(
        &self,
        proof: WatchSpectrumProof,
        now: Instant,
    ) -> bool {
        self.is_enabled()
            && self.current_snapshot_identity() == proof.identity
            && proof.age(now).is_some_and(|age| age < LIVE_FOR)
    }

    pub(crate) fn try_watch_spectrum(
        &self,
        now: Instant,
        copy: bool,
    ) -> Option<(WatchSpectrumProof, i64, Option<WatchSpectrumFrames>)> {
        if !self.is_enabled() {
            return None;
        }
        let gap = self
            .pcm_gap_sequence
            .load(std::sync::atomic::Ordering::Acquire);
        if !self.pcm_gap_still_current(gap) {
            return None;
        }
        let before = self.current_snapshot_identity();
        let selection = AnalysisSelection::decode(before.selection, self.layout)?;
        if before.stream_generation == 0
            || selection.mode != AnalysisViewMode::Spectrum
            || matches!(selection.view, SpectrumView::Channel(_))
        {
            return None;
        }

        let read = |written_at: Option<Instant>,
                    continuity: Option<u64>,
                    primary: &SpectrumFrame,
                    side: Option<&SpectrumFrame>| {
            let input_end = self.latest_presentation_end()?;
            let proof = WatchSpectrumProof {
                identity: before,
                continuity,
                written_at: written_at?,
                frame_end: primary.presentation_end_samples,
                sample_rate: primary.sample_rate,
            };
            if !proof.is_fresh(now, input_end)
                || primary.generation != selection.generation
                || primary.scope != selection.scope
                || primary.sample_rate != self.sample_rate
            {
                return None;
            }
            Some((
                proof,
                input_end,
                copy.then(|| WatchSpectrumFrames {
                    primary: primary.clone(),
                    side: side.cloned(),
                }),
            ))
        };

        let frames = if selection.mid_side {
            // Both halves are from one stamped stereo aperture, never from two independent reads.
            let pair = self.latest_mid_side.try_lock().ok()?;
            let frame = pair.value.as_ref().filter(|_| pair.identity == before)?;
            read(
                pair.spectrum_written_at,
                (frame.continuity != 0).then_some(frame.continuity),
                &frame.mid,
                Some(&frame.side),
            )?
        } else {
            let history = self.history.try_lock().ok()?;
            let frame = history.value.newest().filter(|frame| {
                history.identity == before
                    && frame.view == selection.view.to_abi()
                    && frame.channel_mode == selection.channel_mode()
            })?;
            let (_, _, continuity) = history.value.continuity_span()?;
            read(history.spectrum_written_at, Some(continuity), frame, None)?
        };
        (self.pcm_gap_still_current(gap)
            && self.is_enabled()
            && before == self.current_snapshot_identity())
        .then_some(frames)
    }
}

#[cfg(test)]
impl SpectrumRuntime {
    pub(crate) fn seed_watch_spectrum_for_test(&self, at: Instant) {
        self.seed_watch_spectrum_frame_for_test(at, 48_000, -70.0);
    }

    pub(crate) fn seed_watch_spectrum_frame_for_test(&self, at: Instant, endpoint: i64, db: f32) {
        use crate::spectrum::{SpectrumChannelMode, SpectrumLayout, SPECTRUM_SCHEMA_VERSION};
        use std::sync::atomic::Ordering;

        self.enabled.store(true, Ordering::Release);
        let identity = self.current_snapshot_identity();
        let selection = self.selection();
        let layout = SpectrumLayout::for_scope(self.sample_rate, selection.scope).unwrap();
        self.latest_presentation_end
            .store(endpoint, Ordering::Release);
        let make = |mode, view, dbfs| SpectrumFrame {
            schema_version: SPECTRUM_SCHEMA_VERSION,
            sample_rate: layout.sample_rate,
            scope: layout.scope,
            aperture_samples: layout.aperture_samples as u32,
            fft_size: layout.fft_size as u32,
            band_count: 256,
            presentation_end_samples: endpoint,
            generation: selection.generation,
            channel_mode: mode,
            view,
            channels: 2,
            min_hz: layout.min_hz,
            max_hz: layout.max_hz,
            windowed_energy: 0.25,
            dbfs,
        };
        let mut bands = [db; 256];
        bands[..6].copy_from_slice(&[-144.0, -120.0, -119.999, -119.5, 7.5, 10.0]);
        if selection.mid_side {
            let mut slot = self.latest_mid_side.lock().unwrap();
            slot.value = crate::MidSideSpectrumFrame::from_frames(
                make(SpectrumChannelMode::Mid, SpectrumView::Mid.to_abi(), bands),
                make(
                    SpectrumChannelMode::Side,
                    SpectrumView::Side.to_abi(),
                    [-80.0; 256],
                ),
            );
            slot.identity = identity;
            slot.spectrum_written_at = Some(at);
        } else {
            let mut slot = self.history.lock().unwrap();
            slot.value.push(make(
                selection.channel_mode(),
                selection.view.to_abi(),
                bands,
            ));
            slot.identity = identity;
            slot.spectrum_written_at = Some(at);
        }
    }

    pub(crate) fn while_watch_spectrum_busy_for_test(&self, test: impl FnOnce()) {
        let release = self.hold_spectrum_history_for_test();
        test();
        release();
    }

    pub(crate) fn hold_spectrum_history_for_test(&self) -> impl FnOnce() + '_ {
        let guard = self.history.lock().unwrap();
        move || drop(guard)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::channel_layout::ChannelLayout;
    use std::sync::atomic::Ordering;

    #[test]
    fn watch_mix_display_spectrum_retires_old_stream_even_with_same_endpoint() {
        let runtime = SpectrumRuntime::new(48_000, ChannelLayout::stereo());
        let t0 = Instant::now();
        runtime.seed_watch_spectrum_for_test(t0);
        assert!(runtime.try_watch_spectrum(t0, true).is_some());
        runtime.stream_generation.fetch_add(1, Ordering::AcqRel);
        assert!(runtime.try_watch_spectrum(t0, true).is_none());
        runtime.seed_watch_spectrum_for_test(t0);
        assert!(runtime.try_watch_spectrum(t0, true).is_some());
        assert!(runtime.try_watch_spectrum(t0 + LIVE_FOR, false).is_none());
        runtime
            .latest_presentation_end
            .fetch_add(48_000, Ordering::AcqRel);
        assert!(runtime.try_watch_spectrum(t0, true).is_none());
    }

    #[test]
    fn watch_mix_display_spectrum_actual_worker_stamps_absolute_frame() {
        let runtime = SpectrumRuntime::new(48_000, ChannelLayout::stereo());
        assert!(runtime.set_enabled(true));
        let samples = [0.25; 512];
        let mut position = 0;
        let deadline = Instant::now() + Duration::from_secs(30);
        let mut found = None;
        while Instant::now() < deadline {
            if runtime.push_block_from_audio(&samples, 2, Some(position)) {
                position += 256;
            }
            // The next block never overtakes the worker: a current frame is one for the sound now.
            assert!(runtime.wait_for_input_for_test(Duration::from_secs(10)));
            if let Some((_, _, frames)) = runtime.try_watch_spectrum(Instant::now(), true) {
                found = frames;
                break;
            }
            std::thread::sleep(Duration::from_millis(3));
        }
        let primary = found
            .expect("existing Spectrum worker must publish a current frame")
            .primary;
        assert!(primary.has_valid_layout());
        assert_eq!(primary.view, SpectrumView::Lr.to_abi());
        assert!(runtime.set_enabled(false));
        assert!(runtime.try_watch_spectrum(Instant::now(), false).is_none());
        runtime.shutdown_and_join();
    }
}
