use std::collections::BTreeSet;
use std::fs::File;
use std::io::{self, Read};
use std::path::{Path, PathBuf};

use ebur128::{EbuR128, Mode};
use hound::{SampleFormat, WavReader};
use kirin_measure::channel_layout::ChannelLayout;
use kirin_measure::{MeasureEngine, SessionSummary};
use sha2::{Digest, Sha256};
use tempfile::NamedTempFile;
use zip::ZipArchive;

pub const ARCHIVE_SHA256: &str = "9cc500b4df83f7c21855c74dce795ef5209a752bf884253ae57d0ce512efb062";

#[derive(Clone, Copy, Debug)]
pub struct Point {
    pub frames: u64,
    pub lufs_m: Option<f64>,
    pub lufs_s: Option<f64>,
    pub max_lufs_m: Option<f64>,
    pub max_lufs_s: Option<f64>,
}

#[derive(Debug)]
pub struct Measurement {
    pub name: String,
    pub sample_rate: u32,
    pub channels: usize,
    pub source_frames: u64,
    pub observed_frames: u64,
    pub points: Vec<Point>,
    pub hypha: SessionSummary,
    pub reference_i: Option<f64>,
    pub reference_lra: Option<f64>,
    pub reference_max_true_peak: Option<f64>,
}

impl Measurement {
    pub fn max_m(&self) -> Option<f64> {
        self.points.last().and_then(|point| point.max_lufs_m)
    }

    pub fn max_s(&self) -> Option<f64> {
        self.points.last().and_then(|point| point.max_lufs_s)
    }

    pub fn last_m(&self) -> Option<f64> {
        self.points.last().and_then(|point| point.lufs_m)
    }

    pub fn last_s(&self) -> Option<f64> {
        self.points.last().and_then(|point| point.lufs_s)
    }

    pub fn segment_max_s(&self, segment: usize) -> Option<f64> {
        self.points
            .get((segment + 1) * 60 - 1)
            .and_then(|point| point.max_lufs_s)
    }

    pub fn segment_max_m(&self, segment: usize) -> Option<f64> {
        self.points
            .get((segment + 1) * 8 - 1)
            .and_then(|point| point.max_lufs_m)
    }
}

pub fn archive_path() -> PathBuf {
    std::env::var_os("KIRIN_EBU_TEST_SET_ZIP")
        .map(PathBuf::from)
        .expect("set KIRIN_EBU_TEST_SET_ZIP to the local EBU Loudness Test Set v05 archive")
}

pub fn archive_sha256(path: &Path) -> String {
    let mut file = File::open(path).expect("open EBU archive for SHA-256");
    let mut digest = Sha256::new();
    let mut buffer = [0_u8; 64 * 1024];
    loop {
        let read = file.read(&mut buffer).expect("hash EBU archive");
        if read == 0 {
            break;
        }
        digest.update(&buffer[..read]);
    }
    format!("{:x}", digest.finalize())
}

pub fn archive_wav_names(path: &Path) -> BTreeSet<String> {
    let file = File::open(path).expect("open EBU archive");
    let mut archive = ZipArchive::new(file).expect("read EBU archive");
    (0..archive.len())
        .filter_map(|index| {
            let entry = archive.by_index(index).expect("read EBU archive entry");
            let name = entry.name().expect("decode EBU archive entry name");
            name.to_ascii_lowercase()
                .ends_with(".wav")
                .then(|| name.into_owned())
        })
        .collect()
}

pub fn expected_wav_names() -> BTreeSet<String> {
    let mut names = BTreeSet::from([
        "1kHz Sine -20 LUFS-16bit.wav".to_owned(),
        "1kHz Sine -26 LUFS-16bit.wav".to_owned(),
        "1kHz Sine -40 LUFS-16bit.wav".to_owned(),
        "EBU-reference_listening_signal_pinknoise_500Hz_2kHz_R128.wav".to_owned(),
        "seq-3341-1-16bit.wav".to_owned(),
        "seq-3341-2-16bit.wav".to_owned(),
        "seq-3341-3-16bit-v02.wav".to_owned(),
        "seq-3341-4-16bit-v02.wav".to_owned(),
        "seq-3341-5-16bit-v02.wav".to_owned(),
        "seq-3341-6-5channels-16bit.wav".to_owned(),
        "seq-3341-6-6channels-WAVEEX-16bit.wav".to_owned(),
        "seq-3341-7_seq-3342-5-24bit.wav".to_owned(),
        "seq-3341-2011-8_seq-3342-6-24bit-v02.wav".to_owned(),
        "seq-3341-9-24bit.wav".to_owned(),
        "seq-3341-11-24bit.wav".to_owned(),
        "seq-3341-12-24bit.wav".to_owned(),
        "seq-3341-14-24bit.wav.wav".to_owned(),
        "seq-3342-1-16bit.wav".to_owned(),
        "seq-3342-2-16bit.wav".to_owned(),
        "seq-3342-3-16bit.wav".to_owned(),
        "seq-3342-4-16bit.wav".to_owned(),
    ]);
    for index in 1..=20 {
        names.insert(format!("seq-3341-10-{index}-24bit.wav"));
        names.insert(format!(
            "seq-3341-13-{index}-24bit.wav{}",
            if index > 2 { ".wav" } else { "" }
        ));
    }
    for index in 15..=23 {
        names.insert(format!("seq-3341-{index}-24bit.wav.wav"));
    }
    names
}

fn extract(path: &Path, name: &str) -> NamedTempFile {
    let file = File::open(path).expect("open EBU archive");
    let mut archive = ZipArchive::new(file).expect("read EBU archive");
    let mut source = archive.by_name(name).expect("required EBU WAV");
    let mut destination = NamedTempFile::new().expect("create private EBU test file");
    io::copy(&mut source, &mut destination).expect("extract private EBU test file");
    destination
}

fn decode(path: &Path) -> (u32, usize, Vec<f64>) {
    // Hound is deliberate here: this is the same decoder used by ebur128 0.1.10's official
    // reference_tests.rs and accepts the EBU set's legacy 6-channel WAVE_FORMAT_EXTENSIBLE file.
    let reader = WavReader::open(path).expect("open extracted EBU WAV");
    let spec = reader.spec();
    assert_eq!(spec.sample_format, SampleFormat::Int, "EBU PCM format");
    let denominator = (1_u64 << (spec.bits_per_sample - 1)) as f64;
    let samples = if spec.bits_per_sample <= 16 {
        reader
            .into_samples::<i16>()
            .map(|sample| sample.expect("decode EBU 16-bit PCM") as f64 / denominator)
            .collect()
    } else {
        reader
            .into_samples::<i32>()
            .map(|sample| sample.expect("decode EBU 24-bit PCM") as f64 / denominator)
            .collect()
    };
    (spec.sample_rate, spec.channels as usize, samples)
}

/// Live Meter Session: no offline padding, resampling, or borrowed prefix.
pub fn stopped_lra_case(
    archive: &Path,
    name: &str,
) -> (u64, kirin_measure::meter_session::MeterSessionSnapshotV2) {
    use kirin_measure::meter_session::{MeterSession, MeterSessionState};

    let extracted = extract(archive, name);
    let (rate, channels, samples) = decode(extracted.path());
    assert_eq!((rate, channels), (48_000, 2), "{name}: native layout");
    assert_eq!(samples.len() % channels, 0, "{name}: complete frames");
    let source_frames = (samples.len() / channels) as u64;
    let layout = ChannelLayout::mono_or_stereo_by_count(channels).expect("stereo layout");
    let mut session = MeterSession::new(rate, layout).expect("live session");
    for chunk in samples.chunks(rate as usize / 10 * channels) {
        assert!(session.push_active(chunk));
    }
    session.pause();
    let result = session.snapshot_v2();
    assert_eq!(result.session.state, MeterSessionState::Paused);
    (source_frames, result)
}

pub fn stopped_lra_case_3342_1(
    archive: &Path,
) -> kirin_measure::meter_session::MeterSessionSnapshotV2 {
    let (frames, result) = stopped_lra_case(archive, "seq-3342-1-16bit.wav");
    assert_eq!(frames, 1_920_000);
    result
}

/// A cut is a view over the licensed source in memory, never a new WAV.
pub fn stop_tp_offset_case(archive: &Path, name: &str, nominal: f64, dense: bool) {
    use kirin_measure::meter_session::{MeterSession, MeterSessionSummaryStatus};
    let extracted = extract(archive, name);
    let (rate, channels, pcm) = decode(extracted.path());
    assert_eq!((rate, channels), (48_000, 2));
    let cut0 = (pcm.len() / channels) / 480 * 480 - 480;
    let source_end = pcm.len() / channels;
    let layout = ChannelLayout::stereo();
    let offsets: Vec<_> = if dense {
        (1..480).collect()
    } else {
        vec![1, 239, 479]
    };
    for end in offsets
        .into_iter()
        .map(|tail| cut0 + tail)
        .chain([source_end])
    {
        let data = &pcm[..end * channels];
        let mut host_session = MeterSession::new(rate, layout).expect("stereo Meter Session");
        let mut oracle = EbuR128::new(channels as u32, rate, Mode::TRUE_PEAK)
            .expect("isolated full-prefix TP oracle");
        oracle.add_frames_f64(data).expect("full-prefix real PCM");
        let expected = 20.0
            * oracle
                .true_peak_at_cutoff()
                .expect("full-prefix cutoff")
                .log10();
        for chunk in data.chunks(256 * channels) {
            assert!(host_session.push_active(chunk));
        }
        let before = host_session.snapshot_v2();
        host_session.pause();
        let after = host_session.snapshot_v2();
        let actual = after.stopped_max_tp.expect("independent stopped TP");
        assert!(
            (actual - expected).abs() <= 0.00002,
            "{name} at {end}: {actual} vs {expected}"
        );
        assert_eq!(before.processed_frames + before.pending_frames, end as u64);
        assert_eq!(after.summary_status, MeterSessionSummaryStatus::Complete);
        assert_eq!(
            (after.processed_frames, after.pending_frames),
            (end as u64, 0)
        );
        assert_eq!(after.session.observed_frames, end as u64);
        if end == source_end {
            assert!((nominal - 0.4..=nominal + 0.2).contains(&actual));
        }
        host_session.reset();
        assert!(host_session.snapshot_v2().stopped_max_tp.is_none());
    }
}

pub fn measure(archive: &Path, name: &str) -> Measurement {
    let extracted = extract(archive, name);
    let (sample_rate, channels, samples) = decode(extracted.path());
    assert_eq!(sample_rate, 48_000, "{name}: sample rate");
    assert_eq!(samples.len() % channels, 0, "{name}: complete frames");

    let mode = Mode::M | Mode::S | Mode::I | Mode::LRA | Mode::TRUE_PEAK;
    let mut reference =
        EbuR128::new(channels as u32, sample_rate, mode).expect("create direct ebur128 reference");
    // The reference above keeps ebur128's default map. At mono and stereo the explicit map is the
    // same weighting, so any drift between the two is a real regression, not a map difference.
    let layout = ChannelLayout::mono_or_stereo_by_count(channels)
        .expect("EBU v05 comparison covers the mono and stereo path");
    let mut hypha = MeasureEngine::new(sample_rate, layout).expect("create Hypha engine");
    let chunk_samples = sample_rate as usize / 10 * channels;
    let mut points = Vec::new();
    for chunk in samples.chunks(chunk_samples) {
        reference
            .add_frames_f64(chunk)
            .expect("feed direct ebur128 reference");
        if let Some(result) = hypha.push(chunk) {
            points.push(Point {
                frames: hypha.total_frames(),
                lufs_m: result.lufs_m,
                lufs_s: result.lufs_s,
                max_lufs_m: hypha.max_lufs_m(),
                max_lufs_s: hypha.max_lufs_s(),
            });
        }
    }

    let reference_max_true_peak = (0..channels as u32)
        .filter_map(|channel| reference.true_peak(channel).ok())
        .filter(|value| value.is_finite() && *value > 0.0)
        .fold(None, |maximum, value| {
            Some(maximum.map_or(value, |current: f64| current.max(value)))
        })
        .map(|linear| 20.0 * linear.log10());
    let source_frames = (samples.len() / channels) as u64;
    let observed_frames = hypha.total_frames();
    let hypha_summary = hypha.finalize();

    Measurement {
        name: name.to_owned(),
        sample_rate,
        channels,
        source_frames,
        observed_frames,
        points,
        hypha: hypha_summary,
        reference_i: reference
            .loudness_global()
            .ok()
            .filter(|value| value.is_finite()),
        reference_lra: reference
            .loudness_range()
            .ok()
            .filter(|value| value.is_finite()),
        reference_max_true_peak,
    }
}

/// Integrated loudness from the pinned ebur128 reference alone, for assets whose layout the
/// plug-ins do not accept. ebur128's default map reads five channels as L, R, C, Ls, Rs and six as
/// L, R, C, LFE (unused), Ls, Rs, which are the orders of the 5.0 and 5.1 assets.
pub fn reference_integrated(archive: &Path, name: &str) -> Option<f64> {
    let extracted = extract(archive, name);
    let (sample_rate, channels, samples) = decode(extracted.path());
    let mut reference = EbuR128::new(channels as u32, sample_rate, Mode::I)
        .expect("create direct ebur128 reference");
    reference
        .add_frames_f64(&samples)
        .expect("feed direct ebur128 reference");
    reference
        .loudness_global()
        .ok()
        .filter(|value| value.is_finite())
}

pub fn fmt(value: Option<f64>) -> String {
    value.map_or_else(|| "---".to_owned(), |value| format!("{value:.3}"))
}
