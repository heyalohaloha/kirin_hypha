use super::*;
use crate::meter_session::{MeterSession, MeterSessionPublication};
use crate::watch_link::{LocalWatchDisplay, WatchMetadata};
use crate::{PairOwnershipLease, RecordStateMachine, SignalState, SignalStateWord};
use std::sync::{
    atomic::{AtomicBool, AtomicU64},
    Arc, Mutex, OnceLock, RwLock,
};
use std::time::Duration;

extern "C" fn live_clock() -> u64 {
    std::panic::catch_unwind(|| {
        static ORIGIN: OnceLock<Instant> = OnceLock::new();
        1_000_000_000 + ORIGIN.get_or_init(Instant::now).elapsed().as_nanos() as u64
    })
    .unwrap_or(0)
}

// Each audio boundary advances the simulated host. A preempted reader cannot
// accidentally turn this protocol check into a race with the 75 ms expiry.
// Real latency traces always use the uninterrupted monotonic clock instead.
static AUDIO_NS: AtomicU64 = AtomicU64::new(1_000_000_000);
extern "C" fn audio_clock() -> u64 {
    std::panic::catch_unwind(|| AUDIO_NS.load(Ordering::Acquire)).unwrap_or(0)
}

fn fixture(
    metadata: Arc<WatchMetadata>,
    signal: Arc<SignalStateWord>,
    meter: Arc<MeterSessionPublication>,
    spectrum: Option<Arc<crate::SpectrumRuntime>>,
) -> PostObservation {
    let mut display = LocalWatchDisplay::new(Some(meter), metadata, 2)
        .with_signal_state(signal.clone())
        .with_capture_tracker(Arc::new(Default::default()));
    if let Some(spectrum) = spectrum {
        display = display.with_spectrum(spectrum);
    }
    let id = || Arc::new(RwLock::new(uuid::Uuid::new_v4().to_string()));
    PostObservation::new(
        PostObservationRuntime {
            instance_id: id(),
            project_hash: id(),
            daw_session_id: id(),
            record_sm: Arc::new(RecordStateMachine::new()),
            post_result: Arc::new(Mutex::new(Default::default())),
            post_layout: crate::plugin_data::MeasurementLayout::new(
                crate::channel_layout::ChannelLayout::stereo(),
            ),
            delta_result: Arc::new(Mutex::new(Default::default())),
            signal_state: signal,
            is_playing: Arc::new(AtomicBool::new(true)),
            comparison_audition_active: Arc::new(AtomicBool::new(false)),
            watch_display: Some(Arc::new(display)),
        },
        PostPairObservationDeps {
            paired_pre_target: Arc::new(Mutex::new(None)),
            pair_pre_name: Arc::new(RwLock::new(String::new())),
            pair_binding_generation: Arc::new(|| 0),
            release_pair_binding_if_current: Arc::new(|_, _| false),
            pair_claimed_at: Arc::new(RwLock::new(0.0)),
            pair_release_notice: Arc::new(RwLock::new(None)),
            pair_owner: Arc::new(PairOwnershipLease::new()),
            latched_pre: Arc::new(Mutex::new(None)),
        },
        PostAnalysisEndpoints::new(None, None),
        Instant::now(),
    )
}

/// A Kirin OS that shows Hypha and reads one file for each instance.
fn look(io: &PostObservation) {
    let folder = io.snapshot.kirin_root().join(".watch_want");
    std::fs::create_dir_all(&folder).unwrap();
    std::fs::write(folder.join("41.json"), r#"{"v":1,"vu":true}"#).unwrap();
}

#[test]
fn watch_dispatch_real_owner_observes_active_then_stop_without_a_following_block() {
    // A stalled host can let the route lease lapse, or wake the reader between the
    // two halves of a stop. The product writes the stop on its next 100 ms cycle;
    // this check forbids that cycle, so a run in which the host itself came back
    // late does not count. On a host that kept time, one lost stop fails at once.
    assert!((0..3).any(|run| stop_reaches_the_file_by_notification(run == 2)));
}

/// The state and the needle of one stop are written well inside this on a host that keeps time.
const HOST_LATE: Duration = Duration::from_millis(20);

fn stop_reaches_the_file_by_notification(last: bool) -> bool {
    // QA captures real time from the same fixture. Never export synthetic
    // clocks as timing evidence. Both modes require the same file contents.
    let trace = std::env::var_os("KIRIN_HYPHA_QA_VU_TRACE_DIR").is_some();
    let clock: extern "C" fn() -> u64 = if trace { live_clock } else { audio_clock };
    let metadata = Arc::new(WatchMetadata::default());
    metadata.bind_live_vu_realtime_clock(clock);
    let signal = Arc::new(SignalStateWord::new(SignalState::Active));
    let mut meter =
        MeterSession::new(44_100, crate::channel_layout::ChannelLayout::stereo()).unwrap();
    let source = Arc::new(MeterSessionPublication::new(meter.snapshot()));
    // The tap input is already measured. Prepare the matching scalar inputs
    // before starting the simulated audio timeline too: a background host
    // can spend seconds on DSP before it even reaches a publication.
    let blocks = 16u32;
    let input = vec![0.125; 2048 * 2];
    let readings: Vec<_> = (0..blocks)
        .map(|_| {
            assert!(meter.push_active(&input));
            meter.snapshot()
        })
        .collect();
    let mut io = fixture(metadata.clone(), signal.clone(), source.clone(), None);
    look(&io);
    let tick = io.service();
    let folder = io.snapshot.kirin_root().join(tick.project_hash);
    let file = folder.join(tick.instance_id).join("post.json");
    assert!(metadata.live_vu_wanted());
    let read =
        || serde_json::from_slice::<serde_json::Value>(&std::fs::read(&file).unwrap()).unwrap();
    let owner = read()["watch_owner_id"].clone();
    assert!(read()["meter_display"]["sampled_at_ms"].is_null());
    // Drive the real worker and POST wakeup on the trace fixture's audio
    // timeline. The only sleep is the remaining time to an audio boundary.
    let span = Duration::from_nanos(2_048_000_000_000 / 44100);
    let advance = move |k: u32| {
        if !trace {
            AUDIO_NS.store(
                1_000_000_000 + (span * k).as_nanos() as u64,
                Ordering::Release,
            );
        }
        clock()
    };
    let shutdown = AtomicBool::new(false);
    let seen = std::thread::scope(|scope| {
        let (tap, feed) = (metadata.clone(), source.clone());
        let published = scope.spawn(move || {
            let start = Instant::now();
            let mut late = Duration::ZERO;
            for (k, reading) in (0..blocks).zip(readings) {
                let stamp = advance(k);
                tap.publish_live_vu_batch(
                    stamp,
                    2,
                    [0.1, 0.2, 0., 0., span.as_secs_f64()],
                    stamp,
                    &[[16666, 800, 1700, 2, 5], [33333, 950, 1900, 1, 3]],
                );
                // An independent 300 ms reading for existing Watch readers.
                feed.publish_meter_feed(reading, true);
                // The stop follows the last block; there is no boundary to wait for.
                if k + 1 == blocks {
                    break;
                }
                if let Some(remaining) =
                    (start + span * (k + 1)).checked_duration_since(Instant::now())
                {
                    std::thread::sleep(remaining);
                }
                late = late.max(start.elapsed().saturating_sub(span * (k + 1)));
            }
            late
        });
        // Re-enter on the same 100 ms deadline as production. Only the
        // notification path may publish between ordinary cycles.
        let mut edges = 0;
        let mut late = Duration::ZERO;
        while !published.is_finished() {
            let begun = Instant::now();
            edges += io.wait_with_watch(Duration::from_millis(100), &shutdown);
            late = late.max(begun.elapsed().saturating_sub(Duration::from_millis(100)));
            look(&io);
            io.service();
        }
        late = late.max(published.join().unwrap());
        // One ordinary cycle after the last block, so the file read here never depends on
        // which of two threads was scheduled first. Nothing publishes beside it.
        let served = Instant::now();
        io.service();
        let active = read();
        assert_eq!(active["watch_owner_id"], owner);
        let legacy = &active["meter_display"];
        assert_eq!(legacy["version"], 1);
        assert_eq!(legacy["channel_count"], 2);
        assert!(legacy["sampled_at_ms"].is_u64());
        assert_eq!(legacy["vu_dbfs_300ms"].as_array().unwrap().len(), 2);
        assert!(legacy["vu_dbfs_300ms"][0].is_number());
        assert_eq!(active["vu_observation"]["state"], "active");
        assert!(active["vu_observation"]["callback_at_ms"].is_number());
        crate::store_signal_state(&signal, SignalState::Inactive);
        metadata.publish_live_vu_stop(advance(blocks));
        late = late.max(served.elapsed());
        // The edge may fall on the cycle boundary, or on a busy host inside the
        // needle spacing. Only the production notification handler can write
        // it now, never a periodic service().
        for _ in 0..5 {
            if read()["vu_observation"]["state"] == "inactive" {
                break;
            }
            let begun = Instant::now();
            edges += io.wait_with_watch(Duration::from_millis(100), &shutdown);
            late = late.max(begun.elapsed().saturating_sub(Duration::from_millis(100)));
        }
        // The state, the first needle and the stop, never one write per sample.
        // Lateness excuses only what depends on time. The contents are checked in every run.
        let excused = !last && late >= HOST_LATE;
        let stopped = read();
        assert_eq!(stopped["watch_owner_id"], owner);
        assert!(active["vu_observation"]["seq"].as_u64().unwrap() <= u64::from(blocks));
        if excused && stopped["vu_observation"]["state"] != "inactive" {
            eprintln!("host {late:?} late: this run does not count");
            return false;
        }
        assert_eq!(stopped["vu_observation"]["state"], "inactive");
        assert_eq!(stopped["vu_observation"]["seq"], blocks + 1);
        assert_eq!(stopped["signal_state"], "inactive");
        assert!(stopped["vu_observation"]["callback_at_ms"].is_number());
        assert!(stopped["meter_display"]["sampled_at_ms"].is_null());
        assert!(stopped["vu_observation"]["measured_at_ms"].is_number());
        if excused && edges > 5 {
            eprintln!("host {late:?} late, {edges} edges: this run does not count");
            return false;
        }
        assert!(edges <= 5, "{edges} edges for {blocks} samples");
        true
    });
    drop(io);
    assert!(!folder.exists(), "the closed runtime left its folders");
    seen
}

#[path = "io_thread_freq_dispatch_tests.rs"]
mod freq;
#[path = "io_thread_space_dispatch_tests.rs"]
mod space;
