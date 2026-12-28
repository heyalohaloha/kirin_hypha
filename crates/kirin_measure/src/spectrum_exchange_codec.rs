#[cfg(not(windows))]
use std::fs;
use std::path::Path;

use uuid::Uuid;

use super::snapshot_path;
use crate::analysis_exchange_transport::{self, AnalysisSlot};
use crate::spectrum::SpectrumScope;
use crate::spectrum::{
    SpectrumChannelMode, SpectrumFrame, SpectrumLayout, SPECTRUM_BAND_COUNT,
    SPECTRUM_SCHEMA_VERSION,
};
use crate::spectrum_runtime::{
    SpectrumClockKind, SpectrumHistory, SpectrumLapOrigin, SPECTRUM_HISTORY_CAPACITY,
};

// Old readers must reject project-clock facts instead of assuming presentation coordinates.
const SNAPSHOT_MAGIC: &[u8; 8] = b"KHSPEC08";
const UNHEARD_SNAPSHOT_MAGIC: &[u8; 8] = b"KHSPEC07";
const LAP_ONLY_SNAPSHOT_MAGIC: &[u8; 8] = b"KHSPEC06";
const LEGACY_SNAPSHOT_MAGIC: &[u8; 8] = b"KHSPEC05";
pub(super) const SNAPSHOT_MAX_BYTES: u64 = 16_384;

pub(super) struct DecodedSnapshot {
    pub(super) request_id: Uuid,
    pub(super) clock_kind: SpectrumClockKind,
    pub(super) history: SpectrumHistory,
}

pub(super) fn read_snapshot(instance_dir: &Path) -> Option<DecodedSnapshot> {
    decode_snapshot(&analysis_exchange_transport::read(
        instance_dir,
        &snapshot_path(instance_dir),
        AnalysisSlot::Spectrum,
        SNAPSHOT_MAX_BYTES,
    )?)
}

pub(super) fn write_snapshot(instance_dir: &Path, bytes: &[u8]) -> std::io::Result<()> {
    analysis_exchange_transport::write(
        instance_dir,
        &snapshot_path(instance_dir),
        AnalysisSlot::Spectrum,
        bytes,
    )
}

pub(super) fn remove_snapshot(instance_dir: &Path) {
    let _ = analysis_exchange_transport::remove(
        instance_dir,
        &snapshot_path(instance_dir),
        AnalysisSlot::Spectrum,
    );
}

#[cfg(not(windows))]
pub(crate) fn read_bounded(path: &Path, maximum_bytes: u64) -> Option<Vec<u8>> {
    (fs::metadata(path).ok()?.len() <= maximum_bytes)
        .then(|| fs::read(path).ok())
        .flatten()
}

pub(super) fn encode_snapshot(
    request_id: Uuid,
    clock_kind: SpectrumClockKind,
    history: &SpectrumHistory,
) -> Vec<u8> {
    let frame_count = history.frames().len().min(u16::MAX as usize) as u16;
    let origin = history.lap_origin();
    let mut bytes = Vec::with_capacity(76 + frame_count as usize * (36 + SPECTRUM_BAND_COUNT * 4));
    bytes.extend_from_slice(if origin.is_some() {
        SNAPSHOT_MAGIC
    } else {
        LAP_ONLY_SNAPSHOT_MAGIC
    });
    bytes.extend_from_slice(&SPECTRUM_SCHEMA_VERSION.to_le_bytes());
    bytes.extend_from_slice(&(SPECTRUM_BAND_COUNT as u16).to_le_bytes());
    bytes.extend_from_slice(
        &history
            .newest()
            .map_or(0, |frame| frame.sample_rate)
            .to_le_bytes(),
    );
    bytes.extend_from_slice(
        &history
            .newest()
            .map_or(0, |frame| frame.aperture_samples)
            .to_le_bytes(),
    );
    bytes.extend_from_slice(
        &history
            .newest()
            .map_or(0, |frame| frame.fft_size)
            .to_le_bytes(),
    );
    bytes.extend_from_slice(&frame_count.to_le_bytes());
    bytes.extend_from_slice(&(clock_kind as u16).to_le_bytes());
    bytes.extend_from_slice(request_id.as_bytes());
    for frame in history.frames() {
        bytes.extend_from_slice(&frame.presentation_end_samples.to_le_bytes());
        bytes.extend_from_slice(&frame.generation.to_le_bytes());
        bytes.push(frame.channel_mode as u8);
        bytes.push(frame.channels);
        // 予約 u16 の 1 バイトを view に使う。フレーム長は変わらない。
        // **どの観測対象で測ったかを運ばないと、L の PRE と C の POST が引き算される。**
        bytes.push(frame.view);
        // The other reserved byte. FULL stays 0, so the frame length and a FULL wire do not change.
        bytes.push(frame.scope as u8);
        bytes.extend_from_slice(&frame.min_hz.to_le_bytes());
        bytes.extend_from_slice(&frame.max_hz.to_le_bytes());
        bytes.extend_from_slice(&frame.windowed_energy.to_le_bytes());
        for value in frame.dbfs {
            bytes.extend_from_slice(&value.to_le_bytes());
        }
    }
    bytes.extend_from_slice(&history.transport_lap().unwrap_or(u64::MAX).to_le_bytes());
    if let Some(origin) = origin {
        bytes.extend_from_slice(origin.origin.as_bytes());
        bytes.extend_from_slice(&history.heard_ns().unwrap_or(0).to_le_bytes());
    }
    bytes
}

pub(super) fn decode_snapshot(bytes: &[u8]) -> Option<DecodedSnapshot> {
    let mut cursor = Cursor::new(bytes);
    let magic = cursor.take(8)?;
    let has_heard = magic == SNAPSHOT_MAGIC;
    let has_origin = has_heard || magic == UNHEARD_SNAPSHOT_MAGIC;
    let has_lap = has_origin || magic == LAP_ONLY_SNAPSHOT_MAGIC;
    (has_lap || magic == LEGACY_SNAPSHOT_MAGIC).then_some(())?;
    (cursor.u16()? == SPECTRUM_SCHEMA_VERSION).then_some(())?;
    (cursor.u16()? as usize == SPECTRUM_BAND_COUNT).then_some(())?;
    let sample_rate = cursor.u32()?;
    let aperture_samples = cursor.u32()?;
    let fft_size = cursor.u32()?;
    // The header names one layout; every frame below must then carry that same scope.
    let layout = [SpectrumScope::Full, SpectrumScope::Low]
        .into_iter()
        .filter_map(|scope| SpectrumLayout::for_scope(sample_rate, scope).ok())
        .find(|layout| {
            layout.aperture_samples == aperture_samples as usize
                && layout.fft_size == fft_size as usize
        })?;
    let frame_count = cursor.u16()? as usize;
    (frame_count <= SPECTRUM_HISTORY_CAPACITY).then_some(())?;
    let clock_kind = SpectrumClockKind::decode(cursor.u16()?)?;
    // FREQ keeps its existing two coordinate meanings. Verified AddClock is stateful-only.
    (clock_kind != SpectrumClockKind::AaxEngine).then_some(())?;
    let request_id = Uuid::from_slice(cursor.take(16)?).ok()?;
    let mut history = SpectrumHistory::with_capacity();
    for _ in 0..frame_count {
        let presentation_end_samples = cursor.i64()?;
        let generation = cursor.u64()?;
        let channel_mode = SpectrumChannelMode::try_from(cursor.u8()?).ok()?;
        let channels = cursor.u8()?;
        ([1, 2].contains(&channels)).then_some(())?;
        if channel_mode == SpectrumChannelMode::Side && channels != 2 {
            return None;
        }
        let view = cursor.u8()?;
        let scope = SpectrumScope::try_from(cursor.u8()?).ok()?;
        (scope == layout.scope).then_some(())?;
        let min_hz = cursor.f32()?;
        let max_hz = cursor.f32()?;
        if min_hz.to_bits() != layout.min_hz.to_bits()
            || max_hz.to_bits() != layout.max_hz.to_bits()
        {
            return None;
        }
        let windowed_energy = cursor.f64()?;
        if !windowed_energy.is_finite() || windowed_energy < 0.0 {
            return None;
        }
        let mut dbfs = [0.0; SPECTRUM_BAND_COUNT];
        for value in &mut dbfs {
            *value = cursor.f32()?;
            if !value.is_finite() || !(-300.0..=100.0).contains(value) {
                return None;
            }
        }
        history.push(SpectrumFrame {
            schema_version: SPECTRUM_SCHEMA_VERSION,
            sample_rate,
            scope,
            aperture_samples,
            fft_size,
            band_count: SPECTRUM_BAND_COUNT as u16,
            presentation_end_samples,
            generation,
            channel_mode,
            view,
            channels,
            min_hz,
            max_hz,
            windowed_energy,
            dbfs,
        });
    }
    let lap = if has_lap {
        Some(cursor.u64()?).filter(|lap| *lap != u64::MAX)
    } else {
        None
    };
    if has_origin {
        let origin = Uuid::from_slice(cursor.take(16)?).ok()?;
        let lap = lap.filter(|_| !origin.is_nil())?;
        history.set_lap_origin(SpectrumLapOrigin { origin, lap });
        if has_heard {
            history.set_heard_ns(Some(cursor.u64()?));
        }
    } else {
        history.set_wire_transport_lap(lap);
    }
    (cursor.remaining() == 0).then_some(DecodedSnapshot {
        request_id,
        clock_kind,
        history,
    })
}

struct Cursor<'a> {
    bytes: &'a [u8],
    offset: usize,
}

impl<'a> Cursor<'a> {
    fn new(bytes: &'a [u8]) -> Self {
        Self { bytes, offset: 0 }
    }

    fn take(&mut self, count: usize) -> Option<&'a [u8]> {
        let end = self.offset.checked_add(count)?;
        let value = self.bytes.get(self.offset..end)?;
        self.offset = end;
        Some(value)
    }

    fn u8(&mut self) -> Option<u8> {
        Some(*self.take(1)?.first()?)
    }
    fn u16(&mut self) -> Option<u16> {
        Some(u16::from_le_bytes(self.take(2)?.try_into().ok()?))
    }
    fn u32(&mut self) -> Option<u32> {
        Some(u32::from_le_bytes(self.take(4)?.try_into().ok()?))
    }
    fn u64(&mut self) -> Option<u64> {
        Some(u64::from_le_bytes(self.take(8)?.try_into().ok()?))
    }
    fn i64(&mut self) -> Option<i64> {
        Some(i64::from_le_bytes(self.take(8)?.try_into().ok()?))
    }
    fn f32(&mut self) -> Option<f32> {
        Some(f32::from_le_bytes(self.take(4)?.try_into().ok()?))
    }
    fn f64(&mut self) -> Option<f64> {
        Some(f64::from_le_bytes(self.take(8)?.try_into().ok()?))
    }
    fn remaining(&self) -> usize {
        self.bytes.len().saturating_sub(self.offset)
    }
}
