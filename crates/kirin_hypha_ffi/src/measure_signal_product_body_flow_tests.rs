//! Stopped AUTO and SIGNAL from the first -60 dBFS press into the body, through the same C ABI as
//! the native callbacks with a simulated clock. Fresh inserts give PRE and POST different project UUIDs.
use super::super::super::native::{
    kirin_hypha_signal_native_pre_end, kirin_hypha_signal_post_rt_block,
    kirin_hypha_signal_pre_rt_block, KirinSignalRtFacts,
};
use super::super::native::{
    kirin_hypha_signal_trial_post, kirin_hypha_signal_trial_pre,
    kirin_hypha_signal_trial_reclaimed, kirin_hypha_signal_trial_service,
    kirin_hypha_signal_trial_start,
};
use super::*;
use std::collections::VecDeque;

// Mirrors KirinSignalRtFacts (signal/ProductSignalApi.h).
#[repr(C)]
#[derive(Clone, Copy, Default)]
struct Facts {
    prepare_epoch: u64,
    route_plan: u64,
    route_prepare_epoch: u64,
    exact_pair: u64,
    callback_ns: u64,
    clock_id: u64,
    clock_epoch: u64,
    capture_offset: u64,
    render_position: i64,
    project_position: i64,
    rate_hz: u32,
    buffer_frames: u32,
    frames: u32,
    input_peak: f32,
    wrapper: u8,
    precision: u8,
    channels: u8,
    transport: u8,
    recording: u8,
    offline: u8,
    bypassed: u8,
    render_source: u8,
    position_valid: u8,
    peak_valid: u8,
    output_reserved: u8,
}
const CHAIN_DELAY: usize = 64;
#[path = "measure_signal_product_daw_rate.rs"]
mod daw_rate;
use daw_rate::{blocks, daw_rate, DAW_RATE};
const PRE_PROJECT: &str = "6f1c2a4e-1111-4c8e-9d2b-0a1b2c3d4e5f";
const POST_PROJECT: &str = "9a8b7c6d-2222-4e5f-8a9b-1c2d3e4f5a6b";

fn put(dest: &mut [u8], value: &str) {
    dest.fill(0);
    dest[..value.len()].copy_from_slice(value.as_bytes());
}

#[derive(Clone, Copy)]
struct Row {
    os: &'static str,
    executable: &'static str,
    version: &'static str,
    wrapper: u8,
    clock_source: u8,
    buffer: u32,
    frames: usize, // the stopped render block
}
const LOGIC_AU: Row = Row {
    os: "macOS 24G720",
    executable: "Logic Pro",
    version: "AUHostVersion 0x000c0400",
    wrapper: 1,
    clock_source: 2,
    buffer: 128,
    frames: 1024, // Logic renders 1024 frames while stopped
};
// Windows VST3 with continuous host time (source 1), and the same hosts when
// only the stopped pair window supplies the render axis.
const CUBASE_WIN: Row = Row {
    os: "Windows 26100",
    executable: "Cubase14",
    version: "14.0.0",
    wrapper: 2,
    clock_source: 1,
    buffer: 480,
    frames: 480,
};
const SONAR_WIN: Row = Row {
    executable: "Sonar",
    version: "31.0.0",
    ..CUBASE_WIN
};
const fn relative(row: Row) -> Row {
    Row {
        clock_source: kirin_measure::CaptureClockSource::StoppedPair as u8,
        ..row
    }
}
const WINDOWS: [Row; 4] = [
    CUBASE_WIN,
    SONAR_WIN,
    relative(CUBASE_WIN),
    relative(SONAR_WIN),
];
fn stopped_pair(row: Row) -> bool {
    row.clock_source == kirin_measure::CaptureClockSource::StoppedPair as u8
}
fn endpoint(row: Row, post: u8, project: &str, instance: &str) -> Endpoint {
    // Plain repr(C) integers and byte arrays.
    let mut e: Endpoint = unsafe { std::mem::zeroed() };
    put(&mut e.host.os, row.os);
    put(&mut e.host.arch, "x86_64");
    put(&mut e.host.executable, row.executable);
    put(&mut e.host.version, row.version);
    put(
        &mut e.build,
        "0123456789abcdef0123456789abcdef01234567:clean:1.1.60",
    );
    put(&mut e.project, project);
    put(&mut e.instance, instance);
    e.host.prepare = 1;
    e.host.clock_epoch = 1;
    e.host.device_identity = 7;
    e.host.rate = daw_rate();
    e.host.buffer = row.buffer;
    e.host.frames = row.frames as u32;
    e.host.wrapper = row.wrapper;
    e.host.channels = 2;
    e.host.precision = 32;
    e.host.clock_source = row.clock_source;
    e.process = std::process::id();
    e.post = post;
    e
}

fn spec(row: Row) -> Prepared {
    Prepared {
        pair: Pair {
            pre: endpoint(row, 0, PRE_PROJECT, "771a0651"),
            post: endpoint(row, 1, POST_PROJECT, "44f0aa12"),
            generation: 5,
            clock: 11,
            plan: 1,
            run: 100,
            take: 101,
        },
        preparation: 14,
    }
}

struct Daw {
    ns: u64,
    render: i64,
    chain: VecDeque<f32>,
    emitted_peak: f32,
    captured: u64,
    left_gain: f32,
    prepare: u64,
    last: (u32, u8),
    probe_a: bool,
    pre_suspended: bool,
    fx: Option<window::Fx>,    // the chain between PRE and POST
    tail_loud: Option<i64>,    // last frame of this block's POST input above -100 dBFS
    full: bool,                // which AUTO list the press chose
    speaker: speaker::Speaker, // what the ordinary output of POST receives
    press: bool,
    bypassed: bool,
}

impl Daw {
    fn new() -> Self {
        Self {
            ns: 1_000_000_000,
            render: 48_000,
            chain: std::iter::repeat_n(0.0, CHAIN_DELAY * 2).collect(),
            emitted_peak: 0.0,
            captured: 0,
            left_gain: 1.0,
            prepare: 1,
            last: (0, 0),
            probe_a: false,
            pre_suspended: false,
            fx: None,
            tail_loud: None,
            full: false,
            speaker: speaker::Speaker::default(),
            press: false,
            bypassed: false,
        }
    }
    /// One stopped callback of PRE then POST, followed by the control service.
    fn block(&mut self, owner: *mut KirinSignalTrialOwner, spec: &Prepared) {
        let host = spec.pair.pre.host;
        let facts = Facts {
            prepare_epoch: self.prepare,
            route_plan: spec.pair.plan,
            route_prepare_epoch: spec.preparation,
            exact_pair: spec.pair.generation,
            callback_ns: self.ns,
            clock_id: spec.pair.clock,
            clock_epoch: spec.preparation,
            capture_offset: self.captured,
            render_position: self.render,
            project_position: 4_800,
            rate_hz: daw_rate(),
            buffer_frames: host.buffer,
            frames: host.frames,
            input_peak: 0.0,
            wrapper: host.wrapper,
            precision: 32,
            channels: 2,
            transport: if self.speaker.playing { 2 } else { 1 },
            recording: 1,
            offline: 1,
            bypassed: if self.bypassed { 2 } else { 1 },
            // The product render clock presents both native sources as one axis.
            render_source: if host.clock_source
                == kirin_measure::CaptureClockSource::StoppedPair as u8
            {
                host.clock_source
            } else {
                2
            },
            position_valid: 1,
            peak_valid: 1,
            output_reserved: 0,
        };
        let abi = (&facts as *const Facts).cast::<KirinSignalRtFacts>();
        let frames = host.frames as usize;
        let (mut left, mut right) = (vec![0_f32; frames], vec![0_f32; frames]);
        let mut written = 0_u32;
        if !self.pre_suspended {
            unsafe {
                kirin_hypha_signal_pre_rt_block(
                    kirin_hypha_signal_trial_pre(owner),
                    abi,
                    left.as_mut_ptr(),
                    right.as_mut_ptr(),
                    &mut written,
                );
            }
        }
        for (l, r) in left.iter().zip(&right) {
            self.emitted_peak = self.emitted_peak.max(l.abs()).max(r.abs());
            let frame = [*l * self.left_gain, *r];
            let frame = self.fx.as_mut().map_or(frame, |fx| fx(frame));
            self.chain.extend(frame);
        }
        let mut original: Vec<f32> = self.chain.drain(..frames * 2).collect();
        if self.probe_a {
            original.fill(0.1234567);
        }
        self.tail_loud = original
            .as_chunks::<2>()
            .0
            .iter()
            .rposition(|f| f.iter().any(|x| x.abs() >= 1.0e-5))
            .map(|i| i as i64);
        let mut out_left: Vec<f32> = original.iter().step_by(2).copied().collect();
        let mut out_right: Vec<f32> = original.iter().skip(1).step_by(2).copied().collect();
        unsafe {
            self.starts_block(owner, spec.pair.run, frames as u32);
            let status = kirin_hypha_signal_post_rt_block(
                kirin_hypha_signal_trial_post(owner),
                abi,
                original.as_ptr(),
                out_left.as_mut_ptr(),
                out_right.as_mut_ptr(),
            );
            self.last = (written, status & 3);
            self.hear(owner, &original, status, &mut out_left, &mut out_right);
            if self.probe_a {
                assert!(out_left
                    .iter()
                    .chain(&out_right)
                    .all(|s| s.to_bits() == 0.1234567_f32.to_bits()));
            }
            if status & 4 != 0 {
                self.captured += frames as u64;
            }
            if written != 0 {
                kirin_hypha_signal_native_pre_end(
                    owner,
                    spec.pair.plan,
                    spec.preparation,
                    spec.pair.generation,
                    spec.pair.run,
                    spec.pair.clock,
                    spec.preparation,
                    self.render + i64::from(written),
                );
            }
            kirin_hypha_signal_trial_service(owner);
        }
        self.ns += frames as u64 * 1_000_000_000 / u64::from(daw_rate());
        self.render += frames as i64;
    }

    /// Run until both ports have returned. `press` is the explicit user action.
    fn take(&mut self, owner: &mut KirinSignalTrialOwner, spec: &Prepared, press: Option<u64>) {
        let raw = owner as *mut KirinSignalTrialOwner;
        let mut pressed = press.is_none();
        self.captured = 0;
        for _ in 0..blocks(3_000) {
            self.block(raw, spec);
            if !pressed {
                pressed =
                    unsafe { kirin_hypha_signal_trial_start(raw, press.unwrap(), 2_000) == 1 };
            }
            if unsafe { kirin_hypha_signal_trial_reclaimed(raw) } == 1 {
                assert!(pressed, "ended before the press was accepted");
                return;
            }
        }
        panic!("run {} never returned both ports", spec.pair.run);
    }
}

fn successor(spec: &Prepared) -> Prepared {
    let mut next = *spec;
    next.pair.run += 2;
    next.pair.take += 2;
    next
}

/// Two presses: -60 and -40 dBFS, a look at the master, then every louder
/// pilot and the first body take. Both presses own what follows by themselves.
fn ladder_into_body(
    daw: &mut Daw,
    at: Prepared,
    automatic: u8,
    plan: Option<body::FixedProgram>,
) -> (Box<KirinSignalTrialOwner>, Prepared, u64) {
    let mut why = 0;
    let limit = if automatic == 1 { 0 } else { -1_800 };
    let mut owner = prepare(&at, limit, automatic, None, plan, &mut why)
        .unwrap_or_else(|| panic!("first stage refused: {why}"));
    if daw.full {
        let chosen = kirin_measure::measure_auto_inventory::session::AutoPlan::Full;
        owner.product.as_mut().unwrap().phase.auto_plan = chosen;
    }
    let (owner, at, pilots) = climb_to_body(daw, owner, at);
    assert_eq!(pilots, if automatic == 1 { 7 } else { 4 }); // -60 -40 -20, then 6 dB steps
    (owner, at, 2)
}

/// Presses only where the offer asks for one: before -60 and before -20 dBFS.
fn climb_to_body(
    daw: &mut Daw,
    mut owner: Box<KirinSignalTrialOwner>,
    mut at: Prepared,
) -> (Box<KirinSignalTrialOwner>, Prepared, u32) {
    let (mut press, mut pilots) = (0, 0);
    loop {
        let phase = &owner.product.as_ref().unwrap().phase;
        if matches!(phase.schedule, Schedule::Body(_)) {
            assert_eq!(press, 2, "two presses reach the body");
            return (owner, at, pilots);
        }
        pilots += 1;
        let asks = owner.product.as_ref().unwrap().continuation() == 0;
        assert_eq!(asks, matches!(pilots, 1 | 3), "pilot {pilots}");
        press += u64::from(asks);
        daw.take(&mut owner, &at, asks.then_some(press));
        let next = successor(&at);
        owner = next_stage(&mut owner, &next, WitnessObservation::Unobserved)
            .unwrap_or_else(|| panic!("the run ended after pilot {pilots}"));
        at = next;
    }
}

fn auto_body(row: Row, takes: usize) -> (usize, bool) {
    // The stopped pair window numbers its own frames from zero.
    let mut daw = Daw::new();
    if stopped_pair(row) {
        daw.render = 0;
    }
    let (mut owner, mut at, press) = ladder_into_body(&mut daw, spec(row), 1, None);
    assert!(std::mem::take(&mut daw.emitted_peak) > 0.0);
    let mut results = 0;
    for index in 0..takes {
        daw.take(&mut owner, &at, None);
        let next = successor(&at);
        let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
        // The result of a finished recipe stays on the returned owner.
        if let Some(report) = owner.product.as_ref().unwrap().phase.report.as_ref() {
            results += 1;
            assert_ne!(report.kind, 18, "unread level: item {}", report.ordinal); // chain only delays
            if report.finished == 1 {
                assert!(following.is_none());
                return (results, true);
            }
        }
        owner = following.unwrap_or_else(|| panic!("take {index}: AUTO stopped before the end"));
        at = next;
        let product = owner.product.as_ref().unwrap();
        assert!(matches!(product.phase.schedule, Schedule::Body(_)));
        assert_eq!(
            product.continuation(),
            press,
            "one press owns the whole body"
        );
    }
    assert!(daw.emitted_peak > 0.0, "the body emitted no sound");
    (results, false)
}

#[test]
fn stopped_logic_auto_reaches_the_body_with_two_presses_for_fresh_inserts() {
    assert!(auto_body(LOGIC_AU, 4).0 >= 1);
}

#[test]
fn stopped_windows_auto_reaches_the_body_with_two_presses() {
    for row in WINDOWS {
        assert!(auto_body(row, 4).0 >= 1);
    }
}

#[test]
#[ignore = "the whole AUTO recipe list on four Windows rows: run with --release"]
fn stopped_windows_auto_reaches_the_last_recipe() {
    for row in WINDOWS {
        assert!(auto_body(row, 20_000).1);
    }
}

#[test]
#[ignore = "the whole AUTO recipe list: run with --release (about a minute)"]
fn stopped_logic_auto_reaches_the_last_recipe() {
    assert!(auto_body(LOGIC_AU, 20_000).1);
}

#[path = "measure_auto_interrupt_tests.rs"]
mod interruptions;
#[path = "measure_signal_product_low_take_tests.rs"]
mod low_takes;
#[path = "measure_auto_resume_tests.rs"]
mod resumption;
#[path = "measure_signal_product_save_tests.rs"]
mod saving;
#[path = "measure_signal_product_window_tests.rs"]
mod window;

/// SIGNAL uses one Sync program. Windows AUTO above carries one body press across recipes.
fn signal_body(row: Row) {
    use kirin_measure::measure_auto_inventory::session::{Cell, Family};
    let at = spec(row);
    let (program, _) = auto::Journey::compile(
        &at,
        -18.0,
        at.pair.run,
        NonZeroU64::new(at.pair.plan).unwrap(),
        48_000,
        Cell::Single(Family::Sync),
        false,
        false,
    )
    .unwrap();
    let mut daw = Daw::new();
    if stopped_pair(row) {
        daw.render = 0; // The stopped pair window numbers its own frames.
    }
    let (mut owner, mut at, _) = ladder_into_body(&mut daw, at, 0, Some(program));
    for _ in 0..3 {
        daw.take(&mut owner, &at, None);
        let next = successor(&at);
        match next_stage(&mut owner, &next, WitnessObservation::Unobserved) {
            Some(following) => {
                owner = following;
                at = next;
            }
            None => break,
        }
    }
    assert!(matches!(
        owner.product.as_ref().unwrap().phase.schedule,
        Schedule::Finished(_)
    ));
}

#[test]
fn stopped_logic_signal_body_finishes_for_fresh_inserts() {
    signal_body(LOGIC_AU);
}

#[test]
fn stopped_windows_signal_body_finishes_for_fresh_inserts() {
    for row in WINDOWS {
        signal_body(row);
    }
}

#[path = "measure_signal_product_return_gain_tests.rs"]
mod return_gain;
#[path = "measure_signal_product_speaker_tests.rs"]
mod speaker;
#[path = "measure_signal_product_stop_release_tests.rs"]
mod stop_release;
#[path = "measure_signal_product_unjudged_hosts_tests.rs"]
mod unjudged_hosts;
