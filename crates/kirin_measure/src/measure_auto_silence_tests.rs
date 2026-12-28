//! AUTO refusal and missing-point paths. A refusal must spend no receipt and
//! no clock span; an accepted or sealed receipt must never be usable twice.
use super::super::Advance::{More, Rejected, Stopped};
use super::super::*;
use crate::measure_export::{Plan, SignalKind, Source};
use crate::measure_probe_signal::program::resolve_cell;
use crate::measure_processing_load::ProcessingLoadSummary;
use crate::measure_result_owner::{MeasureResultOwner, MeasureRunContext};

const SWEEP: Cell = Cell::Single(Family::Sweep);
const PINK: Cell = Cell::Single(Family::Pink);
const NOISE: Cell = Cell::Single(Family::NoiseFloor);
const THDN: Cell = Cell::Single(Family::Thdn);
const CPU: Cell = Cell::Single(Family::Cpu);

fn id(x: u64) -> Id {
    Id::new(x).unwrap()
}
/// A fresh owner every call, so two calls never share a ticket.
fn ticket() -> MeasureTicket {
    ticket_for_buffer(128)
}
fn ticket_for_buffer(buffer_frames: u32) -> MeasureTicket {
    let plan = Plan {
        id: "safety-91".into(),
        signal: Some(SignalKind::Sweep),
        seed: None,
        levels_dbfs: vec![-60.],
        frequencies_hz: vec![],
        step_frames: vec![],
        sync_prefix: None,
        duration_samples: 9600,
        repeats: 1,
        delay_samples: None,
        calibration_id: None,
    };
    let source = MeasureRunContext {
        project_hash: "fixture-project".into(),
        pre_instance_id: "fixture-pre".into(),
        post_instance_id: "fixture-post".into(),
        wrapper: Wrapper::Vst3,
        sample_rate_hz: 48000,
        buffer_frames,
        source: Source::Signal,
        plan,
    };
    MeasureResultOwner::new().unwrap().begin(source).unwrap()
}
fn session(run: u64) -> AutoSession {
    session_for_buffer(run, 128)
}
fn session_for_buffer(run: u64, buffer_frames: u32) -> AutoSession {
    begin_auto(
        RunContext {
            ticket: ticket_for_buffer(buffer_frames),
            run: id(run),
            pair_epoch: id(101),
            project_hash: "fixture-project".into(),
            pre_instance_id: "fixture-pre".into(),
            post_instance_id: "fixture-post".into(),
            os: "test-os".into(),
            daw_version: "test-version".into(),
            host: "test-host".into(),
            hypha_version: "1.1.60".into(),
            wrapper: Wrapper::Vst3,
            sample_rate: 48000,
            buffer_frames,
            block_frames: None,
            calibration: None,
            delay_samples: 4.,
            resumed_runs: Vec::new(),
        },
        AutoPlan::Full,
    )
    .unwrap()
}
/// The real bounded recipe of the next cell, made the one outstanding point.
fn issue(s: &mut AutoSession) -> RecipeTicket {
    let cell = s.next_cell().unwrap();
    let r = resolve_cell(cell, s.context.sample_rate, id(91), s.context.run.get(), 0.);
    s.next_recipe(r.unwrap().recipe).unwrap()
}
/// One proof per receipt on one clock; receipt n starts at frame n × 10⁶.
fn proofs(t: &RecipeTicket, receipts: &[u64]) -> Vec<CaptureProof> {
    let proof = |n: u64| CaptureProof {
        point: t.point,
        receipt: id(n),
        plan: t.recipe.plan,
        digest: t.recipe.program_digest,
        first: 1_000_000 * n as i64,
        clock: id(90),
        epoch: id(33),
        frames: t.recipe.frames,
    };
    receipts.iter().map(|&n| proof(n)).collect()
}
fn metrics(owner: MeasureTicket, t: &RecipeTicket, receipts: &[u64]) -> ObservedMetrics {
    let take = |n: u64| GridGainTake {
        receipt: id(n),
        gain_db: 0.,
    };
    ObservedMetrics {
        owner,
        ticket: t.clone(),
        qualified: true,
        takes: receipts.iter().map(|&n| take(n)).collect(),
        evidence: proofs(t, receipts),
    }
}
/// Accept the next cell with consecutive receipts from `first`.
fn accept(s: &mut AutoSession, first: u64) -> RecipeTicket {
    let t = issue(s);
    let receipts: Vec<u64> = (first..).take(t.recipe.cell.repeats()).collect();
    assert_ne!(s.accept(metrics(s.context.ticket, &t, &receipts)), Rejected);
    t
}
fn gap(s: &mut AutoSession, cell: Cell, why: &str) -> Advance {
    s.unavailable_before_prepare(cell, why.into())
}
fn skip_to(s: &mut AutoSession, cell: Cell) {
    while let Some(next) = s.next_cell().filter(|&c| c != cell) {
        assert_eq!(gap(s, next, "fixture gap"), More);
    }
    assert_eq!(s.next_cell(), Some(cell));
}
/// Safety (receipt 1) and Sync (2, 3, 4) accepted, then gaps up to `cell`.
fn at(cell: Cell) -> AutoSession {
    let mut s = session(21);
    accept(&mut s, 1);
    accept(&mut s, 2);
    skip_to(&mut s, cell);
    s
}
fn unspent(s: &AutoSession, receipts: &[u64]) -> bool {
    receipts.iter().all(|&n| !s.consumed.contains(&id(n)))
}

#[test]
fn silent_return_refusals_leave_the_same_receipts_usable() {
    let mut s = at(NOISE);
    let t = issue(&mut s);
    let owner = s.context.ticket;
    let good = proofs(&t, &[10, 11, 12]);
    let levels = [-120., -119.5, -119.75];
    let mut moved = t.clone();
    moved.point.ordinal += 1;
    let mut reseeded = t.clone();
    reseeded.recipe.seed ^= 1;
    // Each fails only after the earlier proofs of the same call have passed.
    let edits: [fn(&mut [CaptureProof]); 8] = [
        |e| e[2].digest[0] ^= 1,
        |e| e[2].plan = Id::new(92).unwrap(),
        |e| e[1].point.ordinal += 1,
        |e| e[2].frames = Id::new(e[2].frames.get() - 1).unwrap(),
        |e| e[2].receipt = e[0].receipt,
        |e| e[1].first = e[0].first,
        |e| e[2].clock = Id::new(91).unwrap(),
        |e| e[0].first = 0, // before the end of the accepted Sync span
    ];
    let mut cases: Vec<(MeasureTicket, &RecipeTicket, Vec<CaptureProof>, [f64; 3])> = vec![
        (ticket(), &t, good.clone(), levels),
        (owner, &moved, good.clone(), levels),
        (owner, &reseeded, good.clone(), levels),
        (owner, &t, good[..2].to_vec(), levels),
        (owner, &t, proofs(&t, &[10, 11, 12, 13]), levels),
        (owner, &t, good.clone(), [f64::NAN, -120., -120.]),
        (owner, &t, good.clone(), [-120., f64::INFINITY, -120.]),
        (owner, &t, good.clone(), [-120., -120., f64::NEG_INFINITY]),
    ];
    for edit in edits {
        let mut e = good.clone();
        edit(&mut e);
        cases.push((owner, &t, e, levels));
    }
    let span = s.last_span;
    for (i, (who, tk, evidence, values)) in cases.into_iter().enumerate() {
        let got = s.accept_silent_return(who, tk, evidence, values);
        assert_eq!(got, Rejected, "case {i}");
        assert_eq!((s.state(), s.last_span), (More, span), "case {i}");
        assert!(unspent(&s, &[10, 11, 12]), "case {i}");
    }
    assert_eq!(s.accept_silent_return(owner, &t, good, levels), More);
    let o = s.observation(t.point).unwrap();
    assert_eq!(
        (o.receipts.clone(), o.values.clone()),
        ([10, 11, 12].map(id).to_vec(), levels.to_vec())
    );
    assert_eq!(s.next_cell(), Some(THDN));
}

#[test]
fn silence_paths_refuse_every_other_cell_without_spending() {
    let mut s = at(NOISE);
    let owner = s.context.ticket;
    let noise = issue(&mut s);
    let e = proofs(&noise, &[10, 11, 12]);
    let got = s.unavailable_after_capture(owner, &noise, &e, "no floor".into());
    assert_eq!(got, Rejected);
    assert!(unspent(&s, &[10, 11, 12]));
    assert_eq!(s.accept_silent_return(owner, &noise, e, [-120.; 3]), More);
    let t = issue(&mut s);
    assert_eq!(t.recipe.cell, THDN);
    let e = proofs(&t, &[20, 21, 22]);
    assert_eq!(
        s.accept_silent_return(owner, &t, e.clone(), [-90.; 3]),
        Rejected
    );
    assert_eq!(
        s.unavailable_after_capture(owner, &t, &e, "no THD+N".into()),
        Rejected
    );
    assert!(unspent(&s, &[20, 21, 22]));
    assert_eq!(s.accept(metrics(owner, &t, &[20, 21, 22])), More);
}

#[test]
fn sealed_receipts_are_never_reused_and_time_only_moves_forward() {
    let mut s = at(NOISE);
    let owner = s.context.ticket;
    let noise = issue(&mut s);
    let sealed = proofs(&noise, &[10, 11, 12]);
    assert_eq!(
        s.accept_silent_return(owner, &noise, sealed, [-120.; 3]),
        More
    );
    skip_to(&mut s, Cell::Single(Family::Smpte));
    let t = issue(&mut s);
    let end = 12_000_000 + noise.recipe.frames.get() as i64;
    assert_eq!(s.last_span, Some((id(90), id(33), end)));
    let edits: [fn(&mut [CaptureProof], i64); 9] = [
        |e, _| e[0].receipt = Id::new(12).unwrap(), // accepted by NoiseFloor
        |e, _| e[2].receipt = Id::new(10).unwrap(),
        |e, _| e[1].receipt = e[0].receipt, // duplicate within the three
        |e, _| e[2].receipt = e[1].receipt,
        |e, end| e[0].first = end - 1, // before the previous sealed end
        |e, _| e[1].first = e[0].first + e[0].frames.get() as i64 - 1,
        |e, _| e[0].clock = Id::new(91).unwrap(),
        |e, _| e[2].clock = Id::new(91).unwrap(),
        |e, _| e[1].epoch = Id::new(34).unwrap(),
    ];
    let good = proofs(&t, &[20, 21, 22]);
    for (i, edit) in edits.iter().enumerate() {
        let mut e = good.clone();
        edit(&mut e, end);
        let got = s.unavailable_after_capture(owner, &t, &e, "no IMD".into());
        assert_eq!(got, Rejected, "case {i}");
        assert_eq!(s.last_span, Some((id(90), id(33), end)), "case {i}");
        assert!(unspent(&s, &[20, 21, 22]), "case {i}");
    }
    // Contiguous capture is allowed: the first frame may equal the previous end.
    let mut edge = good;
    edge[0].first = end;
    assert_eq!(
        s.unavailable_after_capture(owner, &t, &edge, "no IMD".into()),
        More
    );
}

#[test]
fn unavailable_after_capture_keeps_the_reason_and_burns_the_receipts() {
    let mut s = at(Cell::Single(Family::Smpte));
    let owner = s.context.ticket;
    let (mut prev, mut next) = (4, 20); // 4: the last Sync take
    for family in [Family::Smpte, Family::TwinTone, Family::Alias] {
        skip_to(&mut s, Cell::Single(family));
        let t = issue(&mut s);
        let good = proofs(&t, &[next, next + 1, next + 2]);
        for (who, why) in [(owner, ""), (owner, " \t\n"), (ticket(), "no IMD")] {
            let got = s.unavailable_after_capture(who, &t, &good, why.into());
            assert_eq!(got, Rejected, "{family:?} {why:?}");
        }
        let mut spent = good.clone();
        spent[0].receipt = id(prev); // spent by the previous point
        let got = s.unavailable_after_capture(owner, &t, &spent, "no IMD".into());
        assert_eq!(got, Rejected, "{family:?}");
        assert!(unspent(&s, &[next, next + 1, next + 2]));
        let why = format!("{family:?} unsupported");
        assert_eq!(
            s.unavailable_after_capture(owner, &t, &good, why.clone()),
            More
        );
        assert_eq!(s.unavailable.get(&t.point.ordinal), Some(&why));
        assert!(s.observation(t.point).is_none());
        assert!(!unspent(&s, &[next, next + 1, next + 2]));
        assert_ne!(s.next_cell(), Some(Cell::Single(family)));
        (prev, next) = (next + 2, next + 3);
    }
    // The receipts of the last sealed point (Alias, 26–28) are spent for accept too.
    let t = issue(&mut s);
    assert_eq!(t.recipe.cell, Cell::Single(Family::Left));
    let mut reused = metrics(owner, &t, &[40, 41, 42]);
    reused.takes[0].receipt = id(28);
    reused.evidence[0].receipt = id(28);
    assert_eq!(s.accept(reused), Rejected);
    assert_eq!(s.accept(metrics(owner, &t, &[40, 41, 42])), More);
}

fn load() -> ProcessingLoadSummary {
    ProcessingLoadSummary {
        observations: 200,
        frames: 128,
        sample_rate_hz: 48000,
        median_ms: 0.5,
        p99_ms: 1.25,
        median_budget_percent: 18.75,
        p99_budget_percent: 46.875,
    }
}

#[test]
fn processing_load_only_reads_the_last_pink_take_of_this_run() {
    let mut s = session(21);
    accept(&mut s, 1);
    let sync = accept(&mut s, 2);
    skip_to(&mut s, PINK);
    let pink = accept(&mut s, 7);
    skip_to(&mut s, CPU);
    let owner = s.context.ticket;
    // The CPU item; only the three low takes follow it.
    let ordinal = s.cursor as u32 + 1;
    assert_eq!(ordinal as usize + 3, s.counts().1);
    let edits: [fn(&mut ProcessingLoadSummary); 12] = [
        |v| v.observations = 199,
        |v| v.observations = 201,
        |v| v.frames = 256,
        |v| v.sample_rate_hz = 44100,
        |v| v.median_ms = 2., // above p99
        |v| v.median_ms = 0.,
        |v| v.p99_ms = -1.,
        |v| v.median_budget_percent = 0.,
        |v| v.median_budget_percent = f64::NAN,
        |v| v.p99_budget_percent = f64::INFINITY,
        |v| v.p99_ms = f64::INFINITY,
        |v| v.median_ms = f64::NAN,
    ];
    for (i, edit) in edits.iter().enumerate() {
        let mut v = load();
        edit(&mut v);
        let got = s.accept_load(owner, ordinal, pink.point, id(9), v, 196_096);
        assert_eq!(got, Rejected, "timing {i}");
    }
    let mut foreign = pink.point;
    foreign.run = id(22);
    for (i, (who, n, source, take)) in [
        (ticket(), ordinal, pink.point, 9),
        (owner, ordinal + 1, pink.point, 9), // not the next ordinal
        (owner, ordinal, sync.point, 4),     // last take of Sync, not Pink
        (owner, ordinal, pink.point, 8),     // not the last Pink take
        (owner, ordinal, pink.point, 10),    // never consumed
        (owner, ordinal, foreign, 9),        // another run
    ]
    .into_iter()
    .enumerate()
    {
        let got = s.accept_load(who, n, source, id(take), load(), 196_096);
        assert_eq!(got, Rejected, "source {i}");
        assert_eq!(s.next_cell(), Some(CPU), "source {i}");
    }
    assert_eq!(
        s.accept_load(owner, ordinal, pink.point, id(9), load(), 196_096),
        More
    );
    let mut cpu = pink.point;
    cpu.ordinal = ordinal;
    let o = s.observation(cpu).unwrap();
    assert_eq!(o.recipe.cell, CPU);
    assert!(o.receipts.is_empty());
    assert!(o.evidence.len() == 1 && o.evidence[0].receipt == id(9));
    assert!(s.select(cpu).is_none());
}

#[test]
fn accept_stops_when_unqualified_and_rejects_malformed_takes() {
    let mut s = session(21);
    accept(&mut s, 1);
    let owner = s.context.ticket;
    let t = issue(&mut s);
    let edits: [fn(&mut ObservedMetrics); 9] = [
        |m| m.takes.truncate(2),
        |m| m.takes.push(m.takes[2]), // four takes for three repeats
        |m| m.evidence.truncate(2),
        |m| m.takes[1].gain_db = f64::NAN,
        |m| m.takes[2].gain_db = f64::NEG_INFINITY,
        |m| m.evidence[0].receipt = Id::new(5).unwrap(), // proof of another take
        |m| {
            m.takes[1].receipt = m.takes[0].receipt; // duplicate take
            m.evidence[1].receipt = m.takes[0].receipt;
        },
        |m| m.owner = ticket(),
        |m| {
            m.takes[0].receipt = Id::new(1).unwrap(); // accepted by Safety
            m.evidence[0].receipt = Id::new(1).unwrap();
        },
    ];
    for (i, edit) in edits.iter().enumerate() {
        let mut m = metrics(owner, &t, &[2, 3, 4]);
        edit(&mut m);
        assert_eq!(s.accept(m), Rejected, "case {i}");
        assert!(unspent(&s, &[2, 3, 4]), "case {i}");
    }
    assert_eq!(s.accept(metrics(owner, &t, &[2, 3, 4])), More);
    let sweep = issue(&mut s);
    let mut unqualified = metrics(owner, &sweep, &[5, 6, 7]);
    unqualified.qualified = false;
    assert_eq!(s.accept(unqualified), Stopped);
    assert_eq!((s.state(), s.next_cell()), (Stopped, None));
    assert!(unspent(&s, &[5, 6, 7]));
    assert_eq!(s.accept(metrics(owner, &sweep, &[5, 6, 7])), Rejected);
    assert_eq!(gap(&mut s, SWEEP, "late"), Rejected);
}

#[test]
fn missing_before_prepare_needs_the_next_cell_and_a_reason() {
    let mut s = session(21);
    let safety = Cell::Single(Family::Safety);
    let sync = Cell::Single(Family::Sync);
    assert_eq!(gap(&mut s, safety, " "), Rejected);
    assert_eq!(gap(&mut s, sync, "no lock"), Rejected);
    assert_eq!(gap(&mut s, safety, "no permit"), Stopped);
    assert_eq!((s.state(), s.next_cell()), (Stopped, None));
    let mut s = session(21);
    accept(&mut s, 1);
    assert_eq!(gap(&mut s, sync, "no lock"), Stopped);
    let mut s = at(SWEEP);
    for (cell, why) in [(SWEEP, ""), (SWEEP, "\t \n"), (PINK, "gap"), (NOISE, "gap")] {
        assert_eq!(gap(&mut s, cell, why), Rejected, "{why:?}");
    }
    let t = issue(&mut s);
    assert_eq!(gap(&mut s, SWEEP, "gap"), Rejected);
    assert_eq!(s.unavailable(&t, "  ".into()), Rejected);
    assert_eq!(s.unavailable(&t, "low rate".into()), More);
    assert_eq!(gap(&mut s, PINK, "fixture gap"), More);
    let gaps = BTreeMap::from([(3, "low rate".into()), (4, "fixture gap".into())]);
    assert_eq!(s.unavailable, gaps);
    assert_eq!(s.counts().0, 2);
}

#[test]
fn next_recipe_refuses_a_recipe_that_is_not_the_next_cell() {
    let mut s = at(SWEEP);
    let r = resolve_cell(SWEEP, 48000, id(91), 21, 0.).unwrap().recipe;
    let pink = resolve_cell(PINK, 48000, id(91), 21, 0.).unwrap().recipe;
    assert!(s.next_recipe(pink).is_none());
    let edits: [fn(&mut ResolvedRecipe); 8] = [
        |r| r.level_cdbfs = -1700,
        |r| r.frames = Id::new(r.frames.get() + 1).unwrap(),
        |r| r.definition = Box::default(),
        |r| r.program_digest = [0; 32],
        |r| r.pink_history_digest = Some([1; 32]),
        |r| r.actual_hz = 24000.,
        |r| r.actual_hz = f64::NAN,
        |r| r.waveform.clear(),
    ];
    for (i, edit) in edits.iter().enumerate() {
        let mut v = r.clone();
        edit(&mut v);
        assert!(s.next_recipe(v).is_none(), "case {i}");
        assert_eq!(s.next_cell(), Some(SWEEP), "case {i}");
    }
    let t = s.next_recipe(r.clone()).unwrap();
    assert_eq!((t.point.run, t.point.ordinal), (id(21), 3));
    assert!(s.next_recipe(r).is_none());
}

#[test]
fn select_and_remeasure_only_reopen_locked_measured_signals() {
    let mut s = session(21);
    let safety = accept(&mut s, 1);
    let sync = accept(&mut s, 2);
    let sweep = accept(&mut s, 5);
    let pink = issue(&mut s);
    assert_eq!(s.unavailable(&pink, "fixture gap".into()), More);
    let mut foreign = sweep.point;
    foreign.run = id(22);
    for p in [safety.point, sync.point, pink.point, foreign] {
        assert!(s.select(p).is_none(), "{p:?}");
    }
    assert!(s.observation(foreign).is_none());
    let chosen = s.select(sweep.point).unwrap();
    assert!(chosen.locked);
    assert_eq!(s.remeasure(&chosen), Some(sweep.recipe.clone()));
    let edits: [fn(&mut SignalSelection); 7] = [
        |v| v.locked = false,
        |v| v.recipe.seed ^= 1,
        |v| v.recipe.program_digest[0] ^= 1,
        |v| v.recipe.definition = b"other".to_vec().into(),
        |v| v.context.project_hash = "other-project".into(),
        |v| v.point.run = Id::new(22).unwrap(),
        |v| v.point.ordinal = 4,
    ];
    for (i, edit) in edits.iter().enumerate() {
        let mut v = chosen.clone();
        edit(&mut v);
        assert!(s.remeasure(&v).is_none(), "edit {i}");
    }
}

#[path = "measure_auto_cpu_window_tests.rs"]
mod cpu_window_tests;
