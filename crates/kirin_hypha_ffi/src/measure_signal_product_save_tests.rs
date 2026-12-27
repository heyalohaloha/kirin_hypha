//! Every SIGNAL condition POST can re-run, from the first press to the saved
//! `.hyphameasure`: the same C ABI as the native callbacks, a clipping chain
//! between PRE and POST, then the v1 reader.
//! KIRIN_SIGSAVE_OUT=<dir> keeps the files for the Kirin OS reader.
use super::super::program::ResultPoint;
use super::*;
use crate::measure_display_ffi::{
    kirin_hypha_measure_display_owner_create, kirin_hypha_measure_display_owner_destroy,
    KirinMeasureDisplayOwner,
};
use kirin_measure::measure_auto_inventory::session::{Cell, Family};
use kirin_measure::measure_export::{read_local_json, MeasureDocument, SignalKind};
use kirin_measure::measure_presentation::MeasureState;
use std::ffi::{c_char, c_void};

// Mirrors the product Descriptor (ProductSignalApi.h).
#[repr(C)]
struct Request {
    id: u64,
    seed: u64,
    hz: f64,
    peak: f64,
    frames: u32,
    repeats: u32,
    wave: u32,
    purpose: u32,
    digest: [u8; 32],
}

#[allow(improper_ctypes)] // opaque pointer, never read across the boundary
extern "C" {
    fn kirin_hypha_product_result(
        owner: *const KirinSignalTrialOwner,
        point: *mut ResultPoint,
        bytes: u32,
    ) -> u8;
    fn kirin_hypha_signal_file_copy(owner: *const KirinSignalTrialOwner) -> *mut c_void;
    fn kirin_hypha_signal_file_accept(
        owner: *mut KirinMeasureDisplayOwner,
        raw: *mut c_void,
        run: u64,
        plan: u64,
        generation: u64,
        receipt: u64,
        version: *const c_char,
    ) -> u8;
    fn kirin_hypha_measure_file_presentation_for_mode(
        owner: *mut KirinMeasureDisplayOwner,
        mode: u8,
    ) -> u64;
    fn kirin_hypha_measure_file_prepare(owner: *mut KirinMeasureDisplayOwner, token: u64) -> u64;
    fn kirin_hypha_measure_file_write(
        owner: *mut KirinMeasureDisplayOwner,
        request: u64,
        writer: Option<unsafe extern "C" fn(*mut c_void, *const u8, usize) -> u8>,
        destination: *mut c_void,
    ) -> u8;
}

unsafe extern "C" fn keep(destination: *mut c_void, bytes: *const u8, len: usize) -> u8 {
    std::panic::catch_unwind(|| {
        let out = unsafe { &mut *destination.cast::<Vec<u8>>() };
        out.extend_from_slice(unsafe { std::slice::from_raw_parts(bytes, len) });
        1
    })
    .unwrap_or(0)
}

const PURPOSES: [u32; 20] = [
    11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 26, 27, 28, 32, 33, 34, 35, 40, 41, 42,
];

fn cell(purpose: u32) -> Cell {
    let family = match purpose {
        11 => return Cell::Gain(34, -1800),
        12 => return Cell::Static(-1800),
        13 => Family::Pink,
        14 => Family::TruePeak,
        16 => Family::Loudness,
        17 => Family::TruePeakPair,
        19 => Family::Step,
        21 => Family::AttackRelease,
        23 => Family::Sweep,
        25 => Family::HarmonicSweep,
        26 => Family::Burst,
        27 => Family::Harmonics18,
        28 => Family::Harmonics6,
        32 => Family::Left,
        33 => Family::Right,
        34 => Family::Mid,
        35 => Family::Side,
        40 => Family::Smpte,
        41 => Family::TwinTone,
        _ => Family::Alias,
    };
    Cell::Single(family)
}

/// Something for each condition to read: gain and a soft cubic, a compressor
/// for ATTACK RELEASE and a harder curve for the harmonic sweep.
fn chain(purpose: u32) -> window::Fx {
    let cubic: f32 = if purpose == 25 { 0.3 } else { 0.05 };
    let mut envelope = 0.0_f32;
    Box::new(move |frame: [f32; 2]| {
        if purpose != 21 {
            return frame.map(|x| 0.9 * x - cubic * x * x * x);
        }
        // 5 ms attack, 50 ms release, 4:1 above -18 dBFS.
        let peak = frame[0].abs().max(frame[1].abs());
        let time: f32 = if peak > envelope { 0.005 } else { 0.05 };
        envelope += (peak - envelope) * (1.0 - (-1.0 / (48_000.0 * time)).exp());
        let over = (20.0 * envelope.max(1.0e-9).log10() + 18.0).max(0.0);
        let gain = 10.0_f32.powf(-0.75 * over / 20.0);
        frame.map(|x| gain * x)
    })
}

/// The screen result and the saved bytes (None when POST offers no Save) of one
/// finished re-run. `identity` returns PRE to POST untouched.
fn save(purpose: u32, identity: bool) -> (ResultPoint, Option<Vec<u8>>) {
    save_through(purpose, (!identity).then(|| chain(purpose)))
}

fn save_through(purpose: u32, fx: Option<window::Fx>) -> (ResultPoint, Option<Vec<u8>>) {
    let at = spec(LOGIC_AU);
    let (_, recipe) = auto::Journey::compile(
        &at,
        0.0,
        at.pair.run,
        NonZeroU64::new(at.pair.plan).unwrap(),
        48_000,
        cell(purpose),
        true,
        false,
    )
    .unwrap_or_else(|why| panic!("purpose {purpose}: {why}"));
    let request = Request {
        id: at.pair.plan,
        seed: at.pair.run,
        hz: recipe.actual_hz,
        peak: f64::from(recipe.level_cdbfs) / 100.,
        frames: recipe.frames.get().try_into().unwrap(),
        repeats: 3,
        wave: 0,
        purpose,
        digest: recipe.program_digest,
    };
    let first = unsafe {
        kirin_hypha_product_prepare_diagnostic_v1(
            &at,
            std::mem::size_of::<Prepared>() as u32,
            0,
            0,
            (&request as *const Request).cast(),
            std::mem::size_of::<Request>() as u32,
            0,
            std::ptr::null_mut(),
        )
    };
    assert!(!first.is_null(), "purpose {purpose}: first stage refused");
    let owner = unsafe { Box::from_raw(first) };
    let mut daw = Daw::new();
    daw.fx = fx;
    let (mut owner, mut at, _) = climb_to_body(&mut daw, owner, at);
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
    assert!(
        matches!(
            owner.product.as_ref().unwrap().phase.schedule,
            Schedule::Finished(_)
        ),
        "purpose {purpose}: the three takes did not finish"
    );
    let mut screen = std::mem::MaybeUninit::<ResultPoint>::zeroed();
    let screen = unsafe {
        let size = std::mem::size_of::<ResultPoint>() as u32;
        assert_eq!(
            kirin_hypha_product_result(&*owner, screen.as_mut_ptr(), size),
            1
        );
        screen.assume_init()
    };
    let file = unsafe { kirin_hypha_signal_file_copy(&*owner) };
    if file.is_null() {
        return (screen, None);
    }
    let display = kirin_hypha_measure_display_owner_create();
    let mut bytes = Vec::<u8>::new();
    unsafe {
        assert_eq!(
            kirin_hypha_signal_file_accept(
                display,
                file,
                at.pair.run,
                at.pair.plan,
                at.pair.generation,
                at.pair.take,
                c"1.1.60".as_ptr(),
            ),
            1,
            "purpose {purpose}: v1 refused the document"
        );
        let token = kirin_hypha_measure_file_presentation_for_mode(display, 2);
        let request = kirin_hypha_measure_file_prepare(display, token);
        let destination = std::ptr::from_mut(&mut bytes).cast();
        assert_eq!(
            kirin_hypha_measure_file_write(display, request, Some(keep), destination),
            1
        );
        kirin_hypha_measure_display_owner_destroy(display);
    }
    (screen, Some(bytes))
}

#[test]
fn a_sweep_saves_its_added_frequencies_after_the_response() {
    let (_, bytes) = save(23, false);
    let doc = kirin_measure::measure_export::read_local_json(bytes.unwrap().as_slice()).unwrap();
    let at = doc.results.iter().position(|m| m.id == "response").unwrap();
    assert_eq!(doc.results[at].curve.len(), 31);
    let added = &doc.results[at + 1];
    assert_eq!(
        (added.id.as_str(), added.curve.len()),
        ("response_added", 6)
    );
    assert_eq!(
        (added.unit.as_str(), added.basis),
        ("dB", doc.results[at].basis)
    );
    assert!(doc.plan.frequencies_hz.is_empty());
}

fn check(purpose: u32, doc: &MeasureDocument) {
    let has = |id: &str| {
        doc.results.iter().any(|m| {
            m.id == id
                && (m.value.is_some()
                    || !m.curve.is_empty()
                    || m.state != MeasureState::NotMeasured)
        })
    };
    let names: &[&str] = match purpose {
        11 => &["gain", "thd"],
        12 => &["gain"],
        13 => &["min_coherence"],
        14 | 17 => &["true_peak"],
        16 => &["loudness"],
        21 => &["attack_63"],
        23 => &["response"],
        25 => &["harmonic_peak"],
        27 | 28 => &["thd", "harmonics"],
        32..=35 => &["direct_gain"],
        _ => &["excess"],
    };
    for name in names {
        assert!(
            has(name),
            "purpose {purpose}: {name} missing in {:?}",
            doc.results.iter().map(|m| &m.id).collect::<Vec<_>>()
        );
    }
    let kind = match purpose {
        13 | 16 => SignalKind::Pink,
        21 => SignalKind::Steps,
        23 | 25 | 32..=35 | 42 => SignalKind::Sweep,
        _ => SignalKind::Sine,
    };
    assert_eq!(doc.plan.signal, Some(kind), "purpose {purpose}");
    assert_eq!(doc.plan.repeats, 3, "purpose {purpose}");
}

#[test]
fn every_signal_rerun_with_a_value_is_saved_as_v1() {
    let out = std::env::var_os("KIRIN_SIGSAVE_OUT").map(std::path::PathBuf::from);
    // The runs are independent: share them out so the whole list stays short.
    let saved: Vec<(u32, Option<Vec<u8>>)> = std::thread::scope(|scope| {
        let runs: Vec<_> = PURPOSES
            .chunks(5)
            .map(|some| {
                scope.spawn(move || {
                    some.iter()
                        .map(|&p| (p, save(p, false).1))
                        .collect::<Vec<_>>()
                })
            })
            .collect();
        runs.into_iter()
            .flat_map(|run| run.join().unwrap())
            .collect()
    });
    let (mut refused, mut table) = (vec![], vec![]);
    for (purpose, file) in saved {
        match file {
            // STEP is a DC step and BURST has silence: v1 cannot name either.
            None if matches!(purpose, 19 | 26) => table.push(format!("{purpose}\tno file")),
            None => refused.push(purpose),
            Some(bytes) => {
                assert!(
                    !matches!(purpose, 19 | 26),
                    "purpose {purpose} invented a plan"
                );
                let doc = read_local_json(bytes.as_slice()).unwrap();
                if let Some(dir) = &out {
                    std::fs::write(dir.join(format!("{purpose}.hyphameasure")), &bytes).unwrap();
                }
                check(purpose, &doc);
                let rows: Vec<String> = doc
                    .results
                    .iter()
                    .map(|m| format!("{}[{}]{:?}", m.id, m.curve.len(), m.state))
                    .collect();
                table.push(format!(
                    "{purpose}\t{}\t{}",
                    doc.condition_name,
                    rows.join(" ")
                ));
            }
        }
    }
    println!("{}", table.join("\n"));
    assert!(refused.is_empty(), "no Save for purposes {refused:?}");
}

/// An untouched return has only the f32 test tone's own harmonics: the screen
/// and the file must call that a floor, not a measured THD.
#[test]
fn the_tone_floor_is_not_saved_as_a_measured_distortion() {
    for purpose in [11, 27, 28] {
        let (screen, file) = save(purpose, true);
        let doc = read_local_json(file.unwrap().as_slice()).unwrap();
        let thd = doc.results.iter().find(|m| m.id == "thd").unwrap();
        assert_eq!(
            (thd.state, thd.value),
            (MeasureState::BelowFloor, None),
            "purpose {purpose}"
        );
        let bound = if screen.levels[0][0] < 0. {
            screen.levels[0][0]
        } else {
            screen.value
        };
        let upper = doc
            .results
            .iter()
            .find(|m| m.id == "thd_at_most")
            .expect("separate floor limit");
        assert_eq!(
            (upper.state, upper.unit.as_str()),
            (MeasureState::Measured, "dB")
        );
        assert_eq!(upper.value.unwrap().to_bits(), bound.to_bits());
        assert_eq!(screen.qualifier, 3, "purpose {purpose}");
        // The analyser's own limit on an untouched path at 48 kHz (B-12444).
        eprintln!("purpose {purpose}: bound {bound}");
        assert!(
            (bound + 132.45).abs() < 0.01,
            "purpose {purpose}: bound {bound}"
        );
    }
}

#[path = "measure_signal_product_imd_floor_tests.rs"]
mod imd_floor;

#[path = "measure_signal_product_capture_limit_tests.rs"]
mod capture_limits;
