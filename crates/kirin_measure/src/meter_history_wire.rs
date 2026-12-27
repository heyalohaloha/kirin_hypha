//! Bounded, versioned TIME transport envelope. IO workers only.
use super::*;
use crate::pass_facts::{PassFacts, PassPoint};
use crate::watch_snapshot_lease::watch_bus::peer::{self, Kind};
#[derive(Clone, Debug, Deserialize, Serialize, PartialEq)]
pub(super) struct WirePoint {
    pub(super) generation: u64,
    pub(super) run_id: u64,
    pub(super) observed_frames: u64,
    pub(super) endpoint_samples: i64,
    pub(super) source: u8,
    pub(super) lufs_m: Option<f64>,
    pub(super) lufs_s: Option<f64>,
    pub(super) true_peak: Option<f64>,
    pub(super) correlation: Option<f64>,
    /// Absent from a PRE that predates PSR in the history; POST then leaves PSR's Δ empty.
    #[serde(default)]
    pub(super) psr: Option<f64>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub(super) pass: Option<PassFacts>,
}

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq)]
pub(super) struct Publication {
    pub(super) schema: u8,
    pub(super) pre_instance_id: String,
    pub(super) watch_owner_id: String,
    pub(super) daw_session_id: String,
    pub(super) sample_rate: u32,
    /// PRE が実際に測っている配置。**引き算が成立するのは同じ map で測った 2 本だけである。**
    /// mono の PRE と stereo の POST は、同じ音を通しても loudness で 3.01 LU ずれる
    /// （mono は 1ch として測り +3.01 dB バイアスを入れない）。その差は連鎖が加えたものではない。
    pub(super) layout: MeasurementLayout,
    pub(super) clock_policy: u8,
    pub(super) points: Vec<WirePoint>,
    pub(super) content_windows: Vec<ContentWirePoint>,
    #[serde(default)]
    pub(super) time: Option<TimePublication>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub(super) psr_window_ms: Option<u32>,
}

#[derive(Deserialize)]
pub(super) struct PreIdentity {
    pub(super) instance_id: String,
    #[serde(default)]
    pub(super) daw_session_id: String,
    #[serde(default)]
    pub(super) watch_owner_id: String,
    #[serde(default)]
    pub(super) signal_state: String,
    #[serde(default)]
    pub(super) name: Option<String>,
    #[serde(default)]
    pub(super) t: Option<String>,
}

#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub(super) struct PairKey {
    pub(super) instance_id: String,
    pub(super) instance_dir: PathBuf,
    pub(super) owner_id: String,
    pub(super) daw_session_id: String,
    pub(super) post_binding: Option<PostBindingProvenance>,
}

pub(super) fn pass_at(passes: &[PassPoint], observed: u64) -> Option<PassFacts> {
    passes
        .iter()
        .find(|point| point.observed == observed)
        .map(|point| point.facts)
}

impl WirePoint {
    pub(super) fn from_history(entry: MeterHistoryEntry, passes: &[PassPoint]) -> Option<Self> {
        Some(Self {
            generation: entry.generation,
            run_id: entry.run_id,
            observed_frames: entry.last_observed_frames,
            endpoint_samples: entry.last_timeline_endpoint_samples?,
            source: exact_source(entry.timeline_source)?,
            lufs_m: finite(entry.lufs_m.mean),
            lufs_s: finite(entry.lufs_s.mean),
            true_peak: finite(entry.true_peak.mean),
            correlation: finite(entry.correlation.mean),
            psr: finite(entry.psr.mean),
            pass: pass_at(passes, entry.last_observed_frames),
        })
    }

    pub(super) fn valid(&self) -> bool {
        matches!(self.source, 1 | 2)
            && [
                self.lufs_m,
                self.lufs_s,
                self.true_peak,
                self.correlation,
                self.psr,
            ]
            .into_iter()
            .flatten()
            .all(f64::is_finite)
    }
}

impl Publication {
    /// Mutate only the temporary comparison projection, not the source file.
    /// A legacy 400 ms sample-peak PSR remains readable but cannot be subtracted.
    pub(super) fn suppress_mixed_psr(&mut self) {
        if self.psr_window_ms != Some(3000) {
            for point in &mut self.points {
                point.psr = None;
            }
            if let Some(time) = self.time.as_mut() {
                for point in &mut time.points {
                    point.values[3] = None;
                }
            }
        }
    }

    /// The same format, written for an earlier owner of this PRE: its current owner replaces it.
    pub(super) fn left_by_another_owner(
        &self,
        identity: &PreIdentity,
        sample_rate: u32,
        layout: &MeasurementLayout,
    ) -> bool {
        self.schema == METER_HISTORY_EXCHANGE_SCHEMA
            && self.sample_rate == sample_rate
            && self.layout == *layout
            && (self.pre_instance_id != identity.instance_id
                || self.watch_owner_id != identity.watch_owner_id
                || self.daw_session_id != identity.daw_session_id)
    }

    pub(super) fn valid_for(
        &self,
        identity: &PreIdentity,
        sample_rate: u32,
        layout: &MeasurementLayout,
    ) -> bool {
        self.schema == METER_HISTORY_EXCHANGE_SCHEMA
            && self.sample_rate == sample_rate
            && self.layout == *layout
            && self.pre_instance_id == identity.instance_id
            && self.watch_owner_id == identity.watch_owner_id
            && self.daw_session_id == identity.daw_session_id
            && self.points.len() <= METER_HISTORY_EXCHANGE_POINTS
            && self.points.iter().all(WirePoint::valid)
            && self.content_windows.len() <= METER_HISTORY_EXCHANGE_POINTS
            && self
                .content_windows
                .iter()
                .all(|point| point.valid(sample_rate))
    }
}

pub(super) fn read_pre_identity(path: &Path) -> Result<PreIdentity, String> {
    read_handed(path, Kind::Snapshot)
}

/// What the PRE handed over in its open slot, else its file.
pub(super) fn read_handed<T: for<'de> Deserialize<'de>>(
    path: &Path,
    kind: Kind,
) -> Result<T, String> {
    match peer::read(path, kind).and_then(|body| serde_json::from_slice(&body).ok()) {
        Some(value) => Ok(value),
        None => read_bounded_json(path),
    }
}

pub(super) fn read_publication(instance_dir: &Path) -> Result<Publication, String> {
    read_handed(
        &instance_dir.join(METER_HISTORY_EXCHANGE_FILE),
        Kind::History,
    )
}

pub(super) fn read_bounded_json<T: for<'de> Deserialize<'de>>(path: &Path) -> Result<T, String> {
    use std::io::Read;
    let regular = || "meter history exchange is not a regular file".to_string();
    if !fs::symlink_metadata(path)
        .map_err(|error| error.to_string())?
        .is_file()
    {
        return Err(regular());
    }
    let mut options = fs::OpenOptions::new();
    options.read(true);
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
    let file = options.open(path).map_err(|error| error.to_string())?;
    let metadata = file.metadata().map_err(|error| error.to_string())?;
    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        use windows_sys::Win32::Storage::FileSystem::FILE_ATTRIBUTE_REPARSE_POINT;
        if metadata.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT != 0 {
            return Err(regular());
        }
    }
    if !metadata.is_file() {
        return Err(regular());
    }
    if metadata.len() > MAX_EXCHANGE_BYTES {
        return Err("meter history exchange exceeds byte limit".to_string());
    }
    let mut bytes = Vec::new();
    file.take(MAX_EXCHANGE_BYTES + 1)
        .read_to_end(&mut bytes)
        .map_err(|error| error.to_string())?;
    if bytes.len() as u64 > MAX_EXCHANGE_BYTES {
        return Err("meter history exchange exceeds byte limit".to_string());
    }
    serde_json::from_slice(&bytes).map_err(|error| error.to_string())
}

// H751: only the explicitly isolated subprocess may enter this fixture.
// No application directory, clock, host project or device is touched.
#[cfg(unix)]
#[test]
#[ignore = "invoked by H751 native 25-pair subprocess runner"]
fn h751_native_locale_child() {
    let locale = std::ffi::CString::new(std::env::var("LC_ALL").unwrap()).unwrap();
    assert!(!unsafe { libc::setlocale(libc::LC_ALL, locale.as_ptr()) }.is_null());
    let dir = std::path::PathBuf::from(std::env::var_os("H751_TEST_DIR").unwrap());
    assert!(
        dir.is_absolute()
            && dir
                .file_name()
                .unwrap()
                .to_string_lossy()
                .starts_with("TEST ONLY ")
    );
    let step = std::env::var("H751_TEST_STEP").unwrap();

    let path = dir.join(METER_HISTORY_EXCHANGE_FILE);
    if step == "send" {
        // The fixed contract fixture includes the full time source span, two observed
        // points, separate legacy rows, and missing values. Product serde round-trips
        // the exact Publication type; no measurement is synthesized by the product.
        let fixture: Publication =
            serde_json::from_slice(&std::fs::read(dir.join("time-contract-fixture.json")).unwrap())
                .unwrap();
        assert!(fixture.time.as_ref().unwrap().valid());
        std::fs::write(&path, serde_json::to_vec(&fixture).unwrap()).unwrap();
    } else if step == "receive" {
        let actual = read_publication(&dir).unwrap();
        assert!(actual.time.as_ref().unwrap().valid());
        assert_eq!(actual.schema, METER_HISTORY_EXCHANGE_SCHEMA);
        assert_eq!(actual.sample_rate, 48000);
        assert_eq!(actual.time.as_ref().unwrap().points.len(), 2);
        assert_eq!(
            actual.time.as_ref().unwrap().points[1].values[0]
                .unwrap()
                .to_bits(),
            (-13.25f64).to_bits()
        );
        assert!(actual.time.as_ref().unwrap().points[1].values[1].is_none());
        std::fs::write(
            dir.join("native-time-receipt.json"),
            serde_json::to_vec(&actual).unwrap(),
        )
        .unwrap();
    } else if step == "verify" {
        let bytes = std::fs::read(dir.join("native-time-receipt.json")).unwrap();
        let value: Publication = serde_json::from_slice(&bytes).unwrap();
        assert_eq!(value, read_publication(&dir).unwrap());
    } else {
        panic!("only send/receive/verify are allowed");
    }
}
