use super::super::{begin_auto, AutoPlan, RunContext};
use super::*;
use crate::measure_export::{Plan, SignalKind, Source, Wrapper};
use crate::measure_result_owner::{MeasureResultOwner, MeasureRunContext};
use std::num::NonZeroU64;

fn session(plan: AutoPlan) -> AutoSession {
    let id = |x| NonZeroU64::new(x).unwrap();
    let source = MeasureRunContext {
        project_hash: "fixture-project".into(),
        pre_instance_id: "fixture-pre".into(),
        post_instance_id: "fixture-post".into(),
        wrapper: Wrapper::Vst3,
        sample_rate_hz: 48000,
        buffer_frames: 128,
        source: Source::Signal,
        plan: Plan {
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
        },
    };
    let context = RunContext {
        ticket: MeasureResultOwner::new().unwrap().begin(source).unwrap(),
        run: id(7),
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
        buffer_frames: 128,
        block_frames: None,
        calibration: None,
        delay_samples: 4.,
        resumed_runs: Vec::new(),
    };
    begin_auto(context, plan).unwrap()
}

/// Items before `next` done, then the stop. Returns where the list goes on.
fn cut(plan: AutoPlan, next: impl Fn(&[Cell]) -> usize) -> (Vec<Cell>, usize, u32) {
    let mut s = session(plan);
    let queue = s.queue.clone();
    let done = next(&queue);
    for k in 1..=done {
        s.unavailable.insert(k as u32, "no take".into());
    }
    s.cursor = done;
    let from = s.resume_groups();
    assert_eq!(s.unavailable.len(), from as usize - 1);
    assert_eq!(s.cursor, from as usize - 1);
    (queue, done, from)
}

fn at(queue: &[Cell], cell: Cell) -> usize {
    queue.iter().position(|&c| c == cell).unwrap()
}

#[test]
fn a_cut_group_starts_again_from_its_head() {
    let head = |q: &[Cell], g| q.iter().position(|&c| group(c) == Some(g)).unwrap();
    for plan in [AutoPlan::Quick, AutoPlan::Full] {
        // In the middle of the gain grid, of the static curve, and before the times.
        let (q, _, from) = cut(plan, |q| head(q, Group::Gain) + 4);
        assert_eq!(from as usize, head(&q, Group::Gain) + 1);
        let (q, _, from) = cut(plan, |q| head(q, Group::Static) + 3);
        assert_eq!(from as usize, head(&q, Group::Static) + 1);
        let (q, _, from) = cut(plan, |q| at(q, Cell::Single(Family::AttackRelease)));
        assert_eq!(from as usize, head(&q, Group::Static) + 1);
        // Every group done: nothing is measured twice.
        let (_, done, from) = cut(plan, |q| at(q, Cell::Single(Family::Smpte)) + 1);
        assert_eq!(from as usize, done + 1);
    }
    // Right after the silent floor, before THD+N.
    let (q, _, from) = cut(AutoPlan::Full, |q| {
        at(q, Cell::Single(Family::NoiseFloor)) + 1
    });
    assert_eq!(from as usize, at(&q, Cell::Single(Family::NoiseFloor)) + 1);
}

#[test]
fn an_added_point_that_would_mix_trials_is_left_out_with_its_reason() {
    let mut s = session(AutoPlan::Full);
    let fixed = s.queue.len();
    s.queue
        .extend([Cell::HistoryStatic(-1800), Cell::HistoryStatic(-600)]);
    (s.refined, s.cursor, s.trial_floor) = (true, fixed - 1, fixed);
    let last = s.queue[fixed - 1];
    assert_eq!(
        s.unavailable_before_prepare(last, "no take".into()),
        Advance::Complete
    );
    assert_eq!(s.cursor, fixed + 2);
    for k in [fixed + 1, fixed + 2] {
        assert_eq!(s.unavailable[&(k as u32)], NOT_ADDED);
    }
}

/// Where the reported stops (11 and 12 items of QUICK) go on: the head of the
/// gain grid, so four items are kept and the list stays resumable.
#[test]
fn a_quick_list_cut_at_eleven_or_twelve_keeps_four_items_and_stays_resumable() {
    for plan in [AutoPlan::Quick, AutoPlan::Full] {
        for done in [5, 11, 12] {
            let mut s = session(plan);
            for k in 1..=done {
                s.unavailable.insert(k as u32, "no take".into());
            }
            s.cursor = done;
            assert_eq!(s.resume_groups(), 5, "{done}");
            assert_eq!(s.passed(), 4);
            assert!(s.can_resume());
        }
    }
}

#[test]
fn n1739_full_every_cut_retains_only_complete_prefix_and_resumes_same_group() {
    let fixed = session(AutoPlan::Full).queue;
    assert_eq!(fixed.len(), 184);
    for done in 0..fixed.len() {
        let mut s = session(AutoPlan::Full);
        for k in 1..=done {
            s.unavailable
                .insert(k as u32, format!("known unavailable ordinal {k}"));
        }
        s.cursor = done;
        let expected = [Group::Gain, Group::Static, Group::Quiet]
            .into_iter()
            .filter(|g| {
                fixed[..done].iter().any(|&c| group(c) == Some(*g))
                    && fixed[done..].iter().any(|&c| group(c) == Some(*g))
            })
            .filter_map(|g| fixed.iter().position(|&c| group(c) == Some(g)))
            .min()
            .unwrap_or(done);
        let before = s.remaining_seconds();
        let next = s.resume_groups();
        assert_eq!(next as usize, expected + 1, "done={done}");
        assert_eq!(s.cursor, expected);
        assert_eq!(s.unavailable.len(), expected);
        for k in 1..=expected {
            assert_eq!(
                s.unavailable[&(k as u32)],
                format!("known unavailable ordinal {k}")
            );
        }
        assert_eq!(s.missing_items().count(), expected);
        assert!(s.remaining_seconds() + 1e-8 >= before);
        assert_eq!(
            s.resume_groups(),
            next,
            "repeat resume must not lose more rows"
        );
        assert_eq!(s.can_resume(), expected >= 2);
        println!(
            "cut={done},retained={expected},next={next},remaining={},queue_capacity_bytes={}",
            s.remaining_seconds(),
            s.queue.capacity() * std::mem::size_of::<Cell>()
        );
    }
}
