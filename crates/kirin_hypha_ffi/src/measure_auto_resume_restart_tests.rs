// Included by measure_auto_resume_tests.rs. The audio device stops and starts again while
// AUTO runs. Each time the trial is cut without the user's Stop and the list is continued.

/// The offer after the device came back: a new preparation, clock and callback epoch.
fn restarted(row: Row, instance: &str, run: u64, times: u64) -> Prepared {
    let mut again = at(row, instance, run + 500 * times);
    again.preparation += times;
    again.pair.clock += times;
    again.pair.pre.host.clock_epoch += times;
    again.pair.post.host.clock_epoch += times;
    again
}

#[test]
fn a_list_survives_three_device_restarts_and_finishes_with_two_presses_each_time() {
    let (row, instance, run) = (LOGIC_AU, "aa000028", 45_000);
    let cuts = [8_u32, 16, 24];
    let mut journal = None;
    let mut kept = std::collections::BTreeSet::new();
    for trial in 0..=cuts.len() {
        let offered = restarted(row, instance, run, trial as u64);
        let mut heard_daw = daw(row);
        let (mut owner, mut spec, presses) = {
            let _wanted = Wanted::arm(trial > 0);
            ladder_into_body(&mut heard_daw, offered, 1, None)
        };
        assert_eq!(presses, 2, "trial {trial}");
        let (done, finished) = loop {
            heard_daw.take(&mut owner, &spec, None);
            heard(&mut owner, &spec);
            let next = successor(&spec);
            let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
            if let Some(report) = owner.product.as_ref().unwrap().phase.report.as_ref() {
                assert_eq!(report.session, run, "the same list");
                assert_eq!(report.gaps >> 31, 0, "never started over");
                let done = report.measured + report.missing;
                let finished = report.finished == 1;
                save(&mut owner, &mut journal);
                if finished || cuts.get(trial).is_some_and(|&cut| done >= cut) {
                    break (done, finished);
                }
            }
            owner = following.expect("AUTO stopped early");
            spec = next;
        };
        let file = journal.as_ref().unwrap();
        let (_, _, by_item) = runs_in(file);
        let items: std::collections::BTreeSet<u32> = by_item.keys().copied().collect();
        assert!(
            items.is_superset(&kept),
            "trial {trial} lost measured items"
        );
        kept = items;
        assert_eq!(file.passed(), done as usize, "trial {trial}");
        assert_eq!(finished, trial == cuts.len(), "trial {trial}");
        if finished {
            drop(owner);
        } else {
            // PRE is gone with its device: no Stop from the user.
            stop(&mut heard_daw, owner, &spec, true);
            assert_eq!(kirin_hypha_auto_parked(run), done, "trial {trial}");
        }
    }
    assert_eq!(
        kirin_hypha_auto_parked(run),
        0,
        "a finished list is not offered again"
    );
}

/// Where POST reads one way out and its own master stays silent, a continuation
/// reaches the body with one press.
#[test]
fn a_continuation_with_a_single_proven_way_out_takes_one_press() {
    let (row, instance, run) = (LOGIC_AU, "aa000029", 49_000);
    let routed = |mut spec: Prepared| {
        (spec.pair.pre.route, spec.pair.pre.topology) = (1, 77);
        (spec.pair.post.route, spec.pair.post.topology) = (1, 77);
        spec.pair.post.wired = 1;
        spec
    };
    let mut first = daw(row);
    let (owner, spec, _) = ladder_into_body(&mut first, routed(at(row, instance, run)), 1, None);
    let (_, owner, spec, _, passed) = items(&mut first, owner, spec, 8, &mut None);
    stop(&mut first, owner, &spec, true);
    assert_eq!(kirin_hypha_auto_parked(run), passed);

    let mut again = daw(row);
    let mut at_step = routed(restarted(row, instance, run, 1));
    let mut why = 0;
    let mut owner = {
        let _wanted = Wanted::arm(true);
        prepare(&at_step, 0, 1, None, None, &mut why).expect("offered")
    };
    let mut presses = Vec::new();
    for pilot in 1..=7 {
        let asks = owner.product.as_ref().unwrap().continuation() == 0;
        if asks {
            presses.push(pilot);
        }
        again.take(&mut owner, &at_step, asks.then_some(presses.len() as u64));
        let next = successor(&at_step);
        owner = next_stage(&mut owner, &next, WitnessObservation::Quiet)
            .unwrap_or_else(|| panic!("the run ended after pilot {pilot}"));
        at_step = next;
    }
    assert_eq!(presses, [1]);
    let product = owner.product.as_ref().unwrap();
    assert!(matches!(product.phase.schedule, Schedule::Body(_)));
    drop(owner);
    assert_eq!(kirin_hypha_auto_parked(run), passed);
}
