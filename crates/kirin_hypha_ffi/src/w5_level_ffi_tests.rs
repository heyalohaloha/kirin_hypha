use super::*;
use crate::audio_push_transaction::kirin_hypha_push_w5;
use kirin_measure::meter_delta_history::MeterHistoryTarget;
use kirin_measure::watch_playback_pass::w5::{ingress::W5MeterReceipt, AcceptedWatchRange};
use kirin_measure::{LatchedPre, LatchedPreReadiness};
use std::ffi::c_void;
use std::time::Duration;

const RATE: u32 = 48_000;
const STEP: usize = 4_800;
const START: i64 = 48_000;
const TICKET: u64 = 1 << 32;
const CLOCK_START_NS: u64 = 1_000_000_000;

thread_local! {
    static READER_CLOCK_NS: std::cell::Cell<u64> = const { std::cell::Cell::new(CLOCK_START_NS) };
}

extern "C" fn reader_clock_ns() -> u64 {
    // Only this polling thread jumps forward. The measurement worker keeps its
    // prior time, exactly modeling a poll before the worker gets its next turn.
    std::panic::catch_unwind(|| READER_CLOCK_NS.with(std::cell::Cell::get)).unwrap_or(0)
}

struct Offer {
    receipt: Option<W5MeterReceipt>,
    accepted: bool,
}

unsafe extern "C" fn release_watch(
    ctx: *mut c_void,
    _: AcceptedWatchRange,
    release: unsafe extern "C" fn(*mut c_void),
    supply: unsafe extern "C" fn(*mut c_void, *const W5MeterReceipt) -> bool,
    cookie: *mut c_void,
) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let offer = unsafe { &mut *ctx.cast::<Offer>() };
        offer.accepted = offer
            .receipt
            .as_ref()
            .is_none_or(|proof| unsafe { supply(cookie, proof) });
        unsafe { release(cookie) };
    }));
}

fn feed(
    engine: &KirinHyphaEngine,
    id: u64,
    project: i64,
    audio: &[f32],
    receipt: Option<W5MeterReceipt>,
) {
    let mut offer = Offer {
        receipt,
        accepted: false,
    };
    let frames = audio.len() / 2;
    engine.note_capture_window(
        true,
        project,
        frames as u64,
        CaptureClockSource::ProjectTimeline,
    );
    assert!(unsafe {
        kirin_hypha_push_w5(
            std::ptr::from_ref(engine).cast_mut(),
            audio.as_ptr(),
            frames,
            2,
            id,
            Some(release_watch),
            std::ptr::from_mut(&mut offer).cast(),
        )
    });
    assert!(offer.accepted, "synchronous Watch receipt was not accepted");
}

fn poll(
    engine: &KirinHyphaEngine,
    binding: &W5Binding,
    ticket: u64,
    frame: &KirinObservatoryFrame,
    packet: &mut KirinW5LevelDelta,
) -> bool {
    unsafe {
        kirin_hypha_poll_w5_level_delta(
            engine,
            binding,
            ticket,
            frame.meter.measurement_epoch,
            frame.meter.generation,
            frame.meter.observed_frames,
            packet,
        )
    }
}

fn check_published_level(gain: f32, check_stop: bool) {
    let temp = tempfile::tempdir().unwrap();
    let project_dir = temp.path().join("project");
    let instance_dir = project_dir.join("pre");
    std::fs::create_dir_all(&instance_dir).unwrap();
    let pre_json = instance_dir.join("pre.json");
    std::fs::write(
        &pre_json,
        br#"{"instance_id":"pre","watch_owner_id":"fixture-owner","daw_session_id":"fixture","signal_state":"active"}"#,
    )
    .unwrap();
    let pre = KirinHyphaEngine::new(RATE, ChannelLayout::stereo());
    let post = KirinHyphaEngine::new(RATE, ChannelLayout::stereo());
    if check_stop {
        READER_CLOCK_NS.with(|clock| clock.set(CLOCK_START_NS));
        assert!(pre.liveness.bind_native_test_clock(reader_clock_ns));
        assert!(post.liveness.bind_native_test_clock(reader_clock_ns));
    }
    // Only the existing measure workers run; there is no live endpoint worker, DAW or real home.
    pre.set_signal_state(KIRIN_SIGNAL_STATE_ACTIVE);
    post.set_signal_state(KIRIN_SIGNAL_STATE_ACTIVE);
    *post.write_role.lock().unwrap() = Some(PluginDataRole::Post);
    post.identity.lock().unwrap().instance_id = "post".into();
    *post.project_hash_cell.write().unwrap() = "project".into();
    let revision = post
        .pair_binding
        .replace_exact(
            "fixture pair".into(),
            LatchedPre {
                name: "fixture pair".into(),
                instance_id: "pre".into(),
                project_dir,
                pre_json: pre_json.clone(),
                daw_session_id: Some("fixture".into()),
                host_process_id: None,
                readiness: LatchedPreReadiness::Confirmed,
            },
        )
        .generation;
    let exact = post
        .pair_binding
        .try_observation_snapshot()
        .unwrap()
        .exact
        .unwrap();
    assert_eq!(exact.project_hash, "project");
    assert_eq!(exact.pre_instance_id, "pre");
    assert_eq!(exact.generation, revision);
    let (a, b) = uuid::Uuid::parse_str(post.pair_owner.owner_id())
        .unwrap()
        .as_u64_pair();
    let claim = *post.pair_claimed_at.read().unwrap();
    assert!(claim.is_finite() && claim > 0.0);
    let binding = W5Binding {
        host_incarnation: [1, 2],
        binding_revision: revision,
        pre_owner: [3, 4],
        post_owner: [a, b],
        claim: claim.to_bits(),
        rate: RATE,
        channels: 2,
        pre_floor: 8,
    };
    let target = MeterHistoryTarget::from_pre_json("pre".into(), &pre_json)
        .unwrap()
        .with_post_binding(post.pair_owner.owner_id(), "post", revision, claim)
        .unwrap();
    let pre_io = pre.meter_delta_history.as_ref().unwrap();
    let post_io = post.meter_delta_history.as_ref().unwrap();
    // A distinct ordinary PRE preroll makes legacy clock incompatible; native clock proof is
    // independently tested with the real TimingObserver. Here the exact synthetic receipt at
    // that seam must reach the original production PCM consumer, Meter, exchange and FFI reader.
    feed(&pre, 1, START - 480, &[0.125; 960], None);
    for step in 0..32 {
        let begin = START + (step * STEP) as i64;
        let raw: Vec<f32> = (begin..begin + STEP as i64)
            .flat_map(|n| {
                let t = n as f64 / f64::from(RATE);
                let v = ((700.0 * t).sin() * (0.14 + 0.05 * (12.0 * t).cos())) as f32;
                [v, -v]
            })
            .collect();
        let affected: Vec<f32> = raw.iter().map(|sample| sample * gain).collect();
        let receipt = W5MeterReceipt {
            pre_owner: binding.pre_owner,
            pre_run: 4,
            local_run: 2,
            clock_revision: 1,
            format_generation: 1,
            project_start: begin,
            pre_processing_start: begin + 480,
            rate: RATE,
            channels: 2,
            ..W5MeterReceipt::default()
        };
        feed(&pre, step as u64 + 2, begin, &raw, Some(receipt));
        feed(
            &post,
            step as u64 + 1,
            begin,
            &affected,
            Some(W5MeterReceipt {
                binding,
                post_ticket: TICKET,
                ..receipt
            }),
        );
    }
    let stop = Instant::now() + Duration::from_secs(20);
    // Follow the host's synthetic block cadence, not an arbitrary short polling sleep.
    let block_period = Duration::from_secs_f64(STEP as f64 / f64::from(RATE));
    let mut next_callback = Instant::now() + block_period;
    let mut frame: KirinObservatoryFrame = unsafe { std::mem::zeroed() };
    let mut packet: KirinW5LevelDelta = unsafe { std::mem::zeroed() };
    let mut pre_published = false;
    let mut cached_proof = false;
    loop {
        if let Ok(()) =
            pre_io.service_pre_endpoint("pre", "fixture", "fixture-owner", &instance_dir)
        {
            pre_published = true;
            post_io.service_post_endpoint(Some(target.clone()));
            cached_proof |= post_io
                .w5_level_delta(&binding, TICKET, Instant::now())
                .is_some();
            if unsafe {
                kirin_hypha_poll_observatory_frame(std::ptr::from_ref(&post).cast_mut(), &mut frame)
            } && frame.meter.observed_frames >= (32 * STEP) as u64
                && poll(&post, &binding, TICKET, &frame, &mut packet)
            {
                break;
            }
        }
        if Instant::now() >= stop {
            let trace = |engine: &KirinHyphaEngine| {
                let session = engine.meter_session.as_ref().unwrap().lock().unwrap();
                let snapshot = session.snapshot();
                (snapshot.observed_frames, session.time_raw_tail(1))
            };
            let sidecar = std::fs::read(instance_dir.join("w5_level_history.json"))
                .ok()
                .and_then(|bytes| serde_json::from_slice::<serde_json::Value>(&bytes).ok());
            let points = sidecar.as_ref().and_then(|data| data["points"].as_array());
            let sidecar_end = points
                .and_then(|rows| rows.last())
                .map(|data| &data["endpoint"]);
            let reason = post_io
                .time_comparison(MeterHistoryResolution::Hz10, 0, u64::MAX, 0)
                .and_then(Result::ok)
                .flatten()
                .map(|view| view.reason);
            panic!(
                "no fresh W5: published={pre_published}, sidecar_count={:?}, sidecar_end={sidecar_end:?}, cached={cached_proof}, legacy_reason={reason:?}, pre={:?}, post={:?}, observed={}, normal_delta={} signal={}",
                points.map(Vec::len), trace(&pre), trace(&post), frame.meter.observed_frames,
                frame.delta_available, frame.signal_state,
            );
        }
        // Ordinary empty callback heartbeat while the supplied audio drains. It supplies no audio,
        // clock or new receipt and cannot extend either role's already-completed Meter window.
        pre.push_samples_transaction(&[], 2);
        post.push_samples_transaction(&[], 2);
        while let Some(remaining) = next_callback.checked_duration_since(Instant::now()) {
            if remaining.is_zero() {
                break;
            }
            std::thread::park_timeout(remaining);
        }
        next_callback = Instant::now() + block_period;
    }
    assert_eq!(
        frame.delta_available, 0,
        "shared Observatory frame remains unchanged"
    );
    assert_eq!(packet.mask, 15);
    assert_eq!(packet.binding_revision, revision);
    assert_eq!(packet.post_ticket, TICKET);
    assert_eq!(packet.observed_frames, frame.meter.observed_frames);
    let expected = 20.0 * f64::from(gain).log10();
    for value in &packet.values[..3] {
        assert!(
            (value - expected).abs() < 0.15,
            "expected {expected}; got {value}"
        );
    }
    assert!(packet.values[3].abs() < 0.15);
    let wrong_claim = W5Binding {
        claim: binding.claim ^ 1,
        ..binding
    };
    let accepted_values = packet.values.map(f64::to_bits);
    assert!(!poll(&post, &wrong_claim, TICKET, &frame, &mut packet));
    assert_eq!(packet.mask, 15, "claim mismatch wrote to its output");
    assert_eq!(
        packet.values.map(f64::to_bits),
        accepted_values,
        "rejected projection changed the caller's four display values",
    );
    assert!(!poll(&post, &binding, TICKET + 1, &frame, &mut packet));
    assert_eq!(
        packet.post_ticket, TICKET,
        "failed read wrote to its output"
    );
    frame.meter.observed_frames -= STEP as u64;
    assert!(!poll(&post, &binding, TICKET, &frame, &mut packet));
    frame.meter.observed_frames += STEP as u64;
    if check_stop {
        assert!(post.heartbeat_live());
        READER_CLOCK_NS.with(|clock| clock.set(CLOCK_START_NS + 399_000_000));
        assert!(
            poll(&post, &binding, TICKET, &frame, &mut packet),
            "the normal POST Delta remains available immediately before 400 ms"
        );
        let before_expiry = packet.values.map(f64::to_bits);
        READER_CLOCK_NS.with(|clock| clock.set(CLOCK_START_NS + 400_000_000));
        assert!(!post.heartbeat_live());
        assert_eq!(
            post.signal_state_abi(),
            KIRIN_SIGNAL_STATE_ACTIVE,
            "worker has not yet consumed the expired heartbeat"
        );
        assert!(
            post_io
                .w5_level_delta(&binding, TICKET, Instant::now())
                .is_some(),
            "the cache is still populated: the reader must fence it directly"
        );
        assert!(
            !poll(&post, &binding, TICKET, &frame, &mut packet),
            "W5 cannot publish the still-cached Delta once the callback reaches 400 ms"
        );
        assert_eq!(packet.mask, 15, "rejected hold modified its caller output");
        assert_eq!(packet.values.map(f64::to_bits), before_expiry);
        return;
    }
    assert!(post
        .pair_binding
        .release_if_current("fixture pair", revision));
    assert!(!poll(&post, &binding, TICKET, &frame, &mut packet));
    assert_eq!(packet.mask, 15, "reselection rejection wrote to its output");
}

#[test]
fn w5_level_ffi_reads_measured_gain_and_rejects_wrong_live_identity() {
    check_published_level(1.0, false);
    check_published_level(0.5, false);
}

#[test]
fn w5_level_ffi_rejects_stale_callback_before_the_worker_clears_active() {
    check_published_level(0.5, true);
}
