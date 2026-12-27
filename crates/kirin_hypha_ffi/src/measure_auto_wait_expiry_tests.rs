// Included by measure_auto_resume_tests.rs. An offer lives 180 seconds. Running
// out while nobody has pressed is not the loss of a returned sound, and leaves no
// permission behind; a pressed take that is cut keeps its own reason.

fn expire_and_service(owner: &mut KirinSignalTrialOwner) -> u8 {
    owner.product.as_ref().unwrap().reader.expire_for_test();
    unsafe {
        kirin_hypha_signal_trial_service(owner);
        assert!(!owner.control.ready_to_press(), "no offer is left");
        assert_eq!(
            kirin_hypha_signal_trial_start(owner, 9, 1_000),
            0,
            "no press"
        );
        kirin_hypha_signal_trial_end_cause(owner)
    }
}

#[test]
fn an_offer_nobody_pressed_runs_out_without_a_lost_read() {
    use crate::measure_display_ffi::signal_rt_port::trial::end_cause::BODY_EXPIRED;
    let spec = at(LOGIC_AU, "aa000018", 41_000);
    let mut daw = daw(LOGIC_AU);
    let mut why = 0;
    let mut owner = prepare(&spec, 0, 1, None, None, &mut why).expect("offered");
    for _ in 0..200 {
        daw.block(&mut *owner, &spec);
    }
    assert_eq!(expire_and_service(&mut owner), BODY_EXPIRED);
    assert_eq!(daw.emitted_peak, 0.0, "no test sound was made");
}

#[test]
fn the_offer_after_the_two_quiet_levels_runs_out_the_same_way() {
    use crate::measure_display_ffi::signal_rt_port::trial::end_cause::BODY_EXPIRED;
    let spec = at(LOGIC_AU, "aa000019", 43_000);
    let mut daw = daw(LOGIC_AU);
    let mut why = 0;
    let mut first = prepare(&spec, 0, 1, None, None, &mut why).expect("offered");
    daw.take(&mut first, &spec, Some(1));
    let next = successor(&spec);
    let mut second = next_stage(&mut first, &next, WitnessObservation::Unobserved)
        .expect("the second quiet level follows by itself");
    daw.take(&mut second, &next, None);
    let look = successor(&next);
    let mut owner = next_stage(&mut second, &look, WitnessObservation::Unobserved)
        .expect("the first loud level is offered");
    daw.emitted_peak = 0.0;
    for _ in 0..200 {
        daw.block(&mut *owner, &look);
    }
    assert_eq!(expire_and_service(&mut owner), BODY_EXPIRED);
    assert_eq!(daw.emitted_peak, 0.0, "no test sound without a new press");
}

/// The plug-in's delay moves 10 ms between two levels: the same stop as before,
/// named as what it was.
#[test]
fn a_delay_that_moves_between_levels_is_named_as_itself() {
    use crate::measure_display_ffi::signal_rt_port::trial::end_cause::DELAY_CHANGED;
    let spec = at(LOGIC_AU, "aa00001b", 47_000);
    let mut daw = daw(LOGIC_AU);
    let mut why = 0;
    let mut first = prepare(&spec, 0, 1, None, None, &mut why).expect("offered");
    daw.take(&mut first, &spec, Some(1));
    let next = successor(&spec);
    let mut owner = next_stage(&mut first, &next, WitnessObservation::Unobserved)
        .expect("the second quiet level follows by itself");
    daw.chain.extend(std::iter::repeat_n(0.0, 480 * 2));
    daw.take(&mut owner, &next, None);
    let third = successor(&next);
    assert!(next_stage(&mut owner, &third, WitnessObservation::Unobserved).is_none());
    assert_eq!(
        unsafe { kirin_hypha_signal_trial_end_cause(&*owner) },
        DELAY_CHANGED
    );
}

#[test]
fn a_pressed_take_that_is_cut_is_still_a_lost_read() {
    use crate::measure_display_ffi::signal_rt_port::trial::end_cause::CAPTURE_INVALID;
    let spec = at(LOGIC_AU, "aa00001a", 45_000);
    let mut daw = daw(LOGIC_AU);
    let mut why = 0;
    let mut owner = prepare(&spec, 0, 1, None, None, &mut why).expect("offered");
    let mut pressed = false;
    for _ in 0..3000 {
        daw.block(&mut *owner, &spec);
        if unsafe { kirin_hypha_signal_trial_start(&mut *owner, 1, 2_000) } == 1 {
            pressed = true;
            break;
        }
    }
    assert!(pressed);
    assert_eq!(expire_and_service(&mut owner), CAPTURE_INVALID);
}
