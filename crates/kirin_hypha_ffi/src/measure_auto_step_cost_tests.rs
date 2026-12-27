//! How long one step of AUTO keeps its caller. The product makes this call on
//! the host's screen thread, so a long step stops the whole DAW window.
use super::*;
use crate::measure_display_ffi::signal_rt_port::trial::product::cancellable::test_mark;
use std::time::{Duration, Instant};

#[test]
#[ignore = "prints the time of every step of the whole Quick list: run with --release --nocapture"]
fn every_step_of_the_quick_list_prints_its_time() {
    let row = WINDOWS[0];
    let mut journal = None;
    let mut side = daw(row);
    let (mut owner, mut spec, _) =
        ladder_into_body(&mut side, at(row, "aa0000c0", 23_000), 1, None);
    let (mut finished, mut worst) = (false, (Duration::ZERO, 0));
    let mut take = 0;
    while !finished {
        let frames = owner.product.as_ref().unwrap().table.samples().len();
        side.take(&mut owner, &spec, None);
        heard(&mut owner, &spec);
        let next = successor(&spec);
        let begun = Instant::now();
        let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
        let stepped = begun.elapsed();
        let (mut kind, mut ordinal, mut stored) = (0, 0, Duration::ZERO);
        if let Some(report) = owner.product.as_ref().unwrap().phase.report.as_ref() {
            (kind, ordinal) = (report.kind, report.ordinal);
            finished = report.finished == 1;
            let begun = Instant::now();
            save(&mut owner, &mut journal);
            stored = begun.elapsed();
        }
        println!(
            "STEP\t{take}\t{frames}\t{ordinal}\t{kind}\t{:.1}\t{:.1}",
            stepped.as_secs_f64() * 1e3,
            stored.as_secs_f64() * 1e3
        );
        if stepped > worst.0 {
            worst = (stepped, take);
        }
        take += 1;
        if !finished {
            owner = following.expect("AUTO stopped early");
            spec = next;
        }
    }
    println!("WORST\t{}\t{:.1}", worst.1, worst.0.as_secs_f64() * 1e3);
}

/// Sets the stop mark part of the way into each long step and prints how long the
/// real analysis takes to leave it. The mark must not wait for the end of the step.
#[test]
#[ignore = "runs the Quick list once per long step and mark time: run with --release --nocapture"]
fn a_stop_mark_leaves_every_long_step_within_half_a_second() {
    use std::sync::atomic::{AtomicBool, Ordering};
    let mut long = Vec::new();
    stop_at(None, &mut |take, stepped| {
        if stepped > Duration::from_millis(150) {
            long.push((take, stepped));
        }
    });
    assert!(!long.is_empty(), "no long step to stop");
    let mut worst = Duration::ZERO;
    for (take, stepped) in long {
        // 印を立ててから呼んだ段は、段の中の見張りで止まり、次の段を作らない。
        let flag = AtomicBool::new(true);
        let left = stop_at(Some((take, Mark::Before, &flag)), &mut |_, _| {});
        assert!(
            left.is_some_and(|(_, made)| !made),
            "take {take}: a marked step made one"
        );
        // 段の中の最後の見張りを過ぎた直後の印は、製品の入口が戻る前に拾って次の段を捨てる。
        static LATE: AtomicBool = AtomicBool::new(false);
        LATE.store(false, Ordering::Release);
        let left = stop_at(
            Some((take, Mark::PastLastCheck(&LATE), &LATE)),
            &mut |_, _| {},
        );
        assert!(
            LATE.load(Ordering::Acquire),
            "take {take}: the late mark was not reached"
        );
        assert!(
            left.is_some_and(|(_, made)| !made),
            "take {take}: a late mark left one"
        );
        for tenth in [1, 3, 5, 7, 9] {
            let flag = AtomicBool::new(false);
            let after = stepped * tenth / 10;
            let left = stop_at(Some((take, Mark::After(after), &flag)), &mut |_, _| {});
            flag.store(false, Ordering::Release);
            let Some((left, made)) = left else { continue };
            // 時間で立てる印は入口の最後の見張りより後にも落ちる。そこで返った段は製品（ProductPair）が
            // 戻った後の live() で捨てる（印は組を外してから立つ）ので、ここでは戻りの速さを見る。
            println!(
                "STOP\t{take}\t{:.1}\t{:.1}\t{:.1}\t{}",
                stepped.as_secs_f64() * 1e3,
                after.as_secs_f64() * 1e3,
                left.as_secs_f64() * 1e3,
                u8::from(made)
            );
            worst = worst.max(left);
        }
    }
    println!("STOPWORST\t{:.1}", worst.as_secs_f64() * 1e3);
    assert!(worst < Duration::from_millis(500), "{worst:?}");
}

#[derive(Clone, Copy)]
enum Mark {
    Before,
    PastLastCheck(&'static std::sync::atomic::AtomicBool),
    After(Duration),
}

/// Runs the Quick list. With `stop`, the mark is set that long into that step and the
/// time from the mark to the step's return comes back with whether a successor was made
/// (None: it returned first).
fn stop_at(
    stop: Option<(usize, Mark, &std::sync::atomic::AtomicBool)>,
    seen: &mut dyn FnMut(usize, Duration),
) -> Option<(Duration, bool)> {
    use std::sync::atomic::Ordering;
    let row = WINDOWS[0];
    let mut journal = None;
    let mut side = daw(row);
    let (mut owner, mut spec, _) =
        ladder_into_body(&mut side, at(row, "aa0000c0", 23_000), 1, None);
    let mut take = 0;
    loop {
        side.take(&mut owner, &spec, None);
        heard(&mut owner, &spec);
        let next = successor(&spec);
        if let Some((_, mark, flag)) = stop.filter(|s| s.0 == take) {
            let (made, marked, returned) = std::thread::scope(|scope| {
                let timed = match mark {
                    Mark::After(after) => Some(scope.spawn(move || {
                        std::thread::sleep(after);
                        let marked = Instant::now();
                        flag.store(true, Ordering::Release);
                        marked
                    })),
                    Mark::PastLastCheck(late) => {
                        test_mark::arm(Some(late));
                        None
                    }
                    Mark::Before => None,
                };
                let before = Instant::now();
                // Before: the check inside the step must stop it, so ask the step itself.
                let made = if matches!(mark, Mark::Before) {
                    // SAFETY: the flag outlives the call.
                    unsafe {
                        kirin_measure::measure_cancel::with_token(flag, || {
                            next_stage(&mut owner, &next, WitnessObservation::Unobserved)
                        })
                    }
                    .is_some()
                } else {
                    product_entry(&mut owner, &next, flag)
                };
                let returned = Instant::now();
                test_mark::arm(None);
                (made, timed.map_or(before, |m| m.join().unwrap()), returned)
            });
            let left = returned.checked_duration_since(marked)?;
            return Some((left, made));
        }
        let begun = Instant::now();
        let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
        seen(take, begun.elapsed());
        let mut finished = false;
        if let Some(report) = owner.product.as_ref().unwrap().phase.report.as_ref() {
            finished = report.finished == 1;
            save(&mut owner, &mut journal);
        }
        if finished {
            return None;
        }
        take += 1;
        owner = following.expect("AUTO stopped early");
        spec = next;
    }
}

/// The entry the product calls. A successor it returns is dropped here, as ProductPair
/// drops one for a pair that was marked.
fn product_entry(
    owner: &mut KirinSignalTrialOwner,
    next: &Prepared,
    flag: &std::sync::atomic::AtomicBool,
) -> bool {
    let size = std::mem::size_of::<Prepared>() as u32;
    // SAFETY: owner, spec and flag are borrowed for the whole call.
    let made = unsafe {
        crate::measure_display_ffi::signal_rt_port::trial::product::cancellable::kirin_hypha_product_next_cancelable(
            owner, next, size, 0, flag,
        )
    };
    if made.is_null() {
        return false;
    }
    // SAFETY: the entry handed this owner to us.
    drop(unsafe { Box::from_raw(made) });
    true
}
