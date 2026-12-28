// Included by measure_auto_resume_tests.rs. Between a Stop and the next press the
// product prepares "continue" offers and drops them again, often several times.
// None of them may move the parked list: the saved file is thawed only when both
// end at the same item, and a sealed file takes no more items.

fn offer(row: Row, instance: &str, run: u64) -> Prepared {
    let mut again = at(row, instance, run);
    again.preparation += 1;
    again.pair.clock += 1;
    again
}

fn drop_unused_offer(again: &Prepared) {
    let mut why = 0;
    let _wanted = Wanted::arm(true);
    drop(prepare(again, 0, 1, None, None, &mut why).expect("offered"));
}

/// Eight items: the stop falls inside LEVEL x FREQ, which a continuation takes again.
fn stopped_after_eight(instance: &str, run: u64, journal: &mut Option<Journal>) -> u32 {
    let row = LOGIC_AU;
    let mut first = daw(row);
    let (owner, spec, _) = ladder_into_body(&mut first, at(row, instance, run), 1, None);
    let (_, owner, spec, _, passed) = items(&mut first, owner, spec, 8, journal);
    stop(&mut first, owner, &spec, false);
    assert_eq!(kirin_hypha_auto_parked(run), passed);
    passed
}

#[test]
fn unused_continue_offers_leave_the_parked_list_alone() {
    let (row, instance, run) = (LOGIC_AU, "aa000010", 25_000);
    let mut journal = None;
    let passed = stopped_after_eight(instance, run, &mut journal);
    for n in 1..=3 {
        drop_unused_offer(&offer(row, instance, run + 100 * n));
        assert_eq!(kirin_hypha_auto_parked(run), passed, "offer {n}");
    }
    assert_eq!(journal.unwrap().passed(), passed as usize);
}

#[test]
fn a_continuation_stopped_before_its_first_item_leaves_the_parked_list_alone() {
    let (row, instance, run) = (LOGIC_AU, "aa000011", 27_000);
    let passed = stopped_after_eight(instance, run, &mut None);
    let mut second = daw(row);
    let (owner, spec, _) = {
        let _wanted = Wanted::arm(true);
        ladder_into_body(&mut second, offer(row, instance, run + 500), 1, None)
    };
    stop(&mut second, owner, &spec, false);
    assert_eq!(kirin_hypha_auto_parked(run), passed);
}

/// The POST display owner: the journal behind the saved file and its backup,
/// with the same calls the product makes.
struct Display(*mut crate::measure_display_ffi::KirinMeasureDisplayOwner);

impl Display {
    fn new(run: u64) -> Self {
        let owner = crate::measure_display_ffi::kirin_hypha_measure_display_owner_create();
        let name = b"pair";
        unsafe { auto_file::kirin_hypha_auto_begin(owner, run, name.as_ptr(), name.len()) };
        Self(owner)
    }
    /// Takes body items; true when the file took every one of them.
    fn take(
        &self,
        daw: &mut Daw,
        mut owner: Box<KirinSignalTrialOwner>,
        mut spec: Prepared,
        count: usize,
    ) -> (bool, Box<KirinSignalTrialOwner>, Prepared) {
        let (mut seen, mut all) = (0, true);
        while seen < count {
            daw.take(&mut owner, &spec, None);
            heard(&mut owner, &spec);
            let next = successor(&spec);
            let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
            let raw = unsafe { kirin_hypha_auto_take_part(&mut *owner) };
            if !raw.is_null() {
                seen += 1;
                let item = unsafe { Box::from_raw(raw.cast::<(Part, Receipt)>()) };
                let r = &item.1;
                let (session, ordinal, stage) = (r.session, r.ordinal, r.stage_run);
                let (plan, epoch, last) = (r.plan_id, r.pair_epoch, r.last_take);
                let finished = u32::from(r.finished);
                all &= unsafe {
                    auto_file::kirin_hypha_auto_accept(
                        self.0,
                        Box::into_raw(item).cast(),
                        session,
                        ordinal,
                        stage,
                        plan,
                        epoch,
                        last,
                        finished,
                    )
                } == 1;
            }
            owner = following.expect("AUTO stopped early");
            spec = next;
        }
        (all, owner, spec)
    }
    /// Whether "continue" is offered (`reopen` 0), or the sealed file thaws (1).
    fn resume(&self, run: u64, reopen: u8) -> bool {
        let passed = kirin_hypha_auto_parked(run);
        unsafe { auto_file::kirin_hypha_auto_resume(self.0, run, passed, reopen) == 1 }
    }
    /// The partial file of a stopped list; its token names the next backup.
    fn seal(&self, run: u64) -> u64 {
        unsafe {
            auto_file::kirin_hypha_auto_curves_begin(self.0, run, 1);
            auto_file::kirin_hypha_auto_seal(self.0, run, 1)
        }
    }
}

impl Drop for Display {
    fn drop(&mut self) {
        unsafe { crate::measure_display_ffi::kirin_hypha_measure_display_owner_destroy(self.0) };
    }
}

/// The reported path: stop, offers come and go, press, more items, stop, and
/// again. Each time the file must take the new items and get a new token.
#[test]
fn a_continued_list_is_saved_and_backed_up_after_every_stop() {
    let (row, instance, run) = (LOGIC_AU, "aa000012", 29_000);
    let display = Display::new(run);
    let mut first = daw(row);
    let (owner, spec, _) = ladder_into_body(&mut first, at(row, instance, run), 1, None);
    let (all, owner, spec) = display.take(&mut first, owner, spec, 8);
    assert!(all);
    stop(&mut first, owner, &spec, false);
    let mut token = display.seal(run);
    assert_ne!(token, 0);
    for n in 1..=2 {
        drop_unused_offer(&offer(row, instance, run + 500 * n - 100));
        let mut next = daw(row);
        let (owner, spec, _) = {
            let _wanted = Wanted::arm(true);
            ladder_into_body(&mut next, offer(row, instance, run + 500 * n), 1, None)
        };
        assert!(display.resume(run, 0), "continue {n} is offered");
        assert!(display.resume(run, 1), "continue {n} thaws the file");
        let (all, owner, spec) = display.take(&mut next, owner, spec, 6);
        assert!(all, "continue {n}: the new items join the file");
        stop(&mut next, owner, &spec, false);
        assert!(display.resume(run, 0), "offered again after stop {n}");
        let sealed = display.seal(run);
        assert!(
            sealed != 0 && sealed != token,
            "stop {n} writes a new backup"
        );
        token = sealed;
    }
}

/// REAPER's topology follows the project's change count, which moves on any
/// edit. The route is still the same, so the list continues; the first safety
/// level compares the gain again.
#[test]
fn a_project_edit_does_not_end_the_continuation() {
    let (row, instance, run) = (LOGIC_AU, "aa000013", 31_000);
    let edited = |spec: &mut Prepared, topology| {
        for side in [&mut spec.pair.pre, &mut spec.pair.post] {
            (side.route, side.topology) = (1, topology);
        }
    };
    let mut spec = at(row, instance, run);
    edited(&mut spec, 5);
    let mut first = daw(row);
    let (owner, spec, _) = ladder_into_body(&mut first, spec, 1, None);
    let (_, owner, spec, ..) = items(&mut first, owner, spec, 2, &mut None);
    stop(&mut first, owner, &spec, false);
    let mut again = offer(row, instance, run + 500);
    edited(&mut again, 6);
    drop_unused_offer(&again);
}

/// The wiring of PRE's way out is part of the route: when it reads differently,
/// the stopped list is not continued into.
#[test]
fn a_changed_way_out_does_not_continue_the_list() {
    let (row, instance, run) = (LOGIC_AU, "aa000016", 37_000);
    let mut journal = None;
    stopped_after_eight(instance, run, &mut journal);
    drop_unused_offer(&offer(row, instance, run + 500));
    let mut rewired = offer(row, instance, run + 600);
    rewired.pair.post.wired = 1;
    let mut why = 0;
    let _wanted = Wanted::arm(true);
    assert!(prepare(&rewired, 0, 1, None, None, &mut why).is_none());
}

/// The user's own Stop beside a withdrawal the user did not press: once the
/// output is back and the trial is let go, both keep the same list. (Until then
/// the trial is still alive and nothing is kept; the product retires it only
/// after POST has its output again.)
#[test]
fn a_users_stop_and_a_cut_keep_the_same_list() {
    let row = LOGIC_AU;
    let mut kept = Vec::new();
    for (instance, run, by_user) in [("aa000014", 33_000, false), ("aa000015", 35_000, true)] {
        let mut first = daw(row);
        let (owner, spec, _) = ladder_into_body(&mut first, at(row, instance, run), 1, None);
        let mut journal = None;
        let (_, mut owner, spec, _, passed) = items(&mut first, owner, spec, 8, &mut journal);
        if by_user {
            unsafe {
                kirin_hypha_signal_trial_user_stop(&mut *owner);
                for _ in 0..200 {
                    first.block(&mut *owner, &spec);
                }
                assert_eq!(kirin_hypha_signal_trial_may_release(&*owner), 1);
                first.speaker.press(); // the one press that gives the output back
            }
        }
        assert_eq!(kirin_hypha_auto_parked(run), 0, "not while the trial lives");
        stop(&mut first, owner, &spec, false);
        assert_eq!(journal.unwrap().passed(), passed as usize);
        drop_unused_offer(&offer(row, instance, run + 500));
        kept.push((passed, kirin_hypha_auto_parked(run)));
    }
    assert_eq!(kept[0], kept[1]);
    assert_eq!(kept[0].0, kept[0].1);
}

/// Rust's own ends carry a code, the first one stays, and the user's Stop has none.
#[test]
fn a_take_that_ends_on_its_own_keeps_its_first_reason() {
    let mut daw = daw(LOGIC_AU);
    let spec = at(LOGIC_AU, "aa000016", 37_000);
    let mut why = 0;
    let mut owner = prepare(&spec, 0, 1, None, None, &mut why).expect("offered");
    for _ in 0..200 {
        daw.block(&mut *owner, &spec);
    }
    assert_eq!(unsafe { kirin_hypha_signal_trial_end_cause(&*owner) }, 0);
    unsafe {
        kirin_hypha_signal_trial_user_stop(&mut *owner);
        kirin_hypha_signal_trial_stop(&mut *owner);
    }
    assert_eq!(unsafe { kirin_hypha_signal_trial_end_cause(&*owner) }, 0);

    let spec = at(LOGIC_AU, "aa000017", 39_000);
    let mut daw = self::daw(LOGIC_AU);
    let mut owner = prepare(&spec, 0, 1, None, None, &mut why).expect("offered");
    for _ in 0..3000 {
        daw.block(&mut *owner, &spec);
        if unsafe { kirin_hypha_signal_trial_start(&mut *owner, 1, 1) } == 1 {
            break;
        }
    }
    std::thread::sleep(std::time::Duration::from_millis(5));
    unsafe { kirin_hypha_signal_trial_service(&mut *owner) };
    let first = unsafe { kirin_hypha_signal_trial_end_cause(&*owner) };
    assert_eq!(
        first,
        crate::measure_display_ffi::signal_rt_port::trial::end_cause::START_EXPIRED,
        "the press ran out"
    );
    unsafe {
        kirin_hypha_signal_trial_stop(&mut *owner);
        kirin_hypha_signal_trial_service(&mut *owner);
    }
    assert_eq!(
        unsafe { kirin_hypha_signal_trial_end_cause(&*owner) },
        first
    );
}
