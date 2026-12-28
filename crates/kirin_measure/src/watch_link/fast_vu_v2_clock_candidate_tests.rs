//! Non-RT clock selection rehearsal fed by the writer's real LargeSlot snapshot.
//! This module has no access path from the shipping writer, no wire type, no
//! observer setter, no serializer and no file sink. An estimate is not proof.
use super::{LargeSlot, LiveVuCheckpoints, Read, POINTS};

const NS: u64 = 1_000_000_000;
const MS: u64 = 1_000_000;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Wrapper {
    Au,
    Vst3,
    Aax,
}

/// An isolated configuration knob, not a user setting or an approval.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
enum Source {
    #[default]
    Off,
    CallbackPlusBuffer,
    HostSchedule,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Binding {
    host_pid: u32,
    session: u64,
    owner: u64,
    generation: u64,
    format_epoch: u64,
    mono_epoch: u64,
    wrapper: Wrapper,
    post: bool,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct BlockKey {
    id: u64,
    first: u64,
    callback_ns: u64,
    frames: u32,
    rate: u32,
    channels: u8,
}

#[derive(Clone, Copy, Debug)]
struct BoundSchedule {
    binding: Binding,
    key: BlockKey,
    start_mono_ns: u64,
}

#[derive(Clone, Copy, Debug)]
enum HostTime {
    Absent,
    RawWrapperTime,
    /// The test fixture independently bound the schedule. Even in this case
    /// it is not an observation that anything was presented.
    FixtureBound(BoundSchedule),
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Estimate {
    source: Source,
    key: BlockKey,
    playable_start_ns: u64,
    due: [u64; POINTS],
    // Deliberately no `end` schedule: only an observed presentation of that
    // frame can admit the separately measured end in the real protocol.
}

fn sample_ns(samples: u64, rate: u32) -> Option<u64> {
    samples.checked_mul(NS)?.checked_div(u64::from(rate))
}

fn trial_estimate(
    source: Source,
    slot: &LargeSlot,
    expected: Binding,
    block_owner: Binding,
    playing: bool,
    host_time: HostTime,
) -> Option<Estimate> {
    if source == Source::Off
        || !playing
        || expected != block_owner
        || expected.host_pid == 0
        || expected.session == 0
        || expected.owner == 0
        || expected.format_epoch == 0
        || expected.mono_epoch == 0
    {
        return None;
    }
    // Identical non-spinning read as the normal writer. No mutation of the
    // two slots, session, lease, writer or its v1 timing.
    let Read::Block(id, b) = slot.block() else {
        return None;
    };
    if b.callback_ns == 0
        || b.generation == 0
        || b.generation != expected.generation
        || b.frames < POINTS as u32
        || !matches!(b.rate, 44_100 | 48_000 | 96_000)
        || !matches!(b.channels, 1 | 2)
    {
        return None;
    }
    b.first_frame.checked_add(u64::from(b.frames))?;
    let key = BlockKey {
        id,
        first: b.first_frame,
        callback_ns: b.callback_ns,
        frames: b.frames,
        rate: b.rate,
        channels: b.channels,
    };
    let start = match (source, host_time) {
        (Source::CallbackPlusBuffer, _) => b
            .callback_ns
            .checked_add(sample_ns(u64::from(b.frames), b.rate)?)?,
        (Source::HostSchedule, HostTime::FixtureBound(h))
            if h.binding == expected && h.key == key && h.start_mono_ns >= b.callback_ns =>
        {
            h.start_mono_ns
        }
        // A raw AU render timestamp/VST3 context tick/AAX sample location is
        // not the bound input. B never substitutes the callback estimate.
        _ => return None,
    };
    let mut due = [0; POINTS];
    let mut previous = None;
    for (d, row) in due.iter_mut().zip(&b.points) {
        let offset = u64::try_from(row[0]).ok()?;
        if offset >= u64::from(b.frames) || previous.map_or(offset != 0, |old| old >= offset) {
            return None;
        }
        *d = start.checked_add(sample_ns(offset, b.rate)?)?;
        previous = Some(offset);
    }
    Some(Estimate {
        source,
        key,
        playable_start_ns: start,
        due,
    })
}

fn binding(wrapper: Wrapper) -> Binding {
    Binding {
        host_pid: 123,
        session: 5,
        owner: 7,
        generation: 8,
        format_epoch: 2,
        mono_epoch: 9,
        wrapper,
        post: true,
    }
}

fn fixture(first: u64, frames: u32, rate: u32, channels: u8, bind: Binding) -> LiveVuCheckpoints {
    LiveVuCheckpoints {
        generation: bind.generation,
        callback_ns: 1 + sample_ns(first, rate).unwrap(),
        first_frame: first,
        frames,
        rate,
        channels,
        points: std::array::from_fn(|i| {
            [
                (i as u32 * frames / POINTS as u32) as i32,
                i as i32,
                0,
                0,
                0,
            ]
        }),
        end: [99, 0, 0, 0],
    }
}

fn fixture_bound(slot: &LargeSlot, binding: Binding, start_mono_ns: u64) -> HostTime {
    let Read::Block(id, b) = slot.block() else {
        panic!("explicit test slot");
    };
    HostTime::FixtureBound(BoundSchedule {
        binding,
        key: BlockKey {
            id,
            first: b.first_frame,
            callback_ns: b.callback_ns,
            frames: b.frames,
            rate: b.rate,
            channels: b.channels,
        },
        start_mono_ns,
    })
}

#[test]
fn n897_on_writer_slot_cannot_select_unbound_clocks_or_promote_estimates() {
    for wrapper in [Wrapper::Au, Wrapper::Vst3, Wrapper::Aax] {
        let good = binding(wrapper);
        let slot = LargeSlot::default();
        assert!(
            trial_estimate(Source::default(), &slot, good, good, true, HostTime::Absent).is_none()
        );
        let mut b = fixture(300, 16384, 48000, 2, good);
        slot.publish(Some(&b));
        let start = b.callback_ns + 80 * MS;
        let bound = fixture_bound(&slot, good, start);
        for host in [HostTime::Absent, HostTime::RawWrapperTime] {
            assert!(trial_estimate(Source::HostSchedule, &slot, good, good, true, host).is_none());
        }
        for wrong in [
            Binding { owner: 100, ..good },
            Binding {
                host_pid: 100,
                ..good
            },
            Binding {
                session: 100,
                ..good
            },
            Binding {
                generation: 100,
                ..good
            },
            Binding {
                format_epoch: 100,
                ..good
            },
            Binding {
                mono_epoch: 100,
                ..good
            },
            Binding {
                post: false,
                ..good
            },
            Binding {
                wrapper: if wrapper == Wrapper::Aax {
                    Wrapper::Vst3
                } else {
                    Wrapper::Aax
                },
                ..good
            },
        ] {
            assert!(
                trial_estimate(Source::CallbackPlusBuffer, &slot, wrong, good, true, bound)
                    .is_none()
            );
            let wrong_host = fixture_bound(&slot, wrong, start);
            assert!(
                trial_estimate(Source::HostSchedule, &slot, good, good, true, wrong_host).is_none()
            );
        }
        assert!(trial_estimate(Source::HostSchedule, &slot, good, good, false, bound).is_none());
        let e = trial_estimate(Source::HostSchedule, &slot, good, good, true, bound).unwrap();
        assert_eq!(e.due[0], start);
        assert!(e.due.windows(2).all(|x| x[0] < x[1]));
        assert!(e.due[48] < start + sample_ns(16384, 48000).unwrap());
        assert!(slot.presented_for(b.generation, b.callback_ns).is_none()); // the same slot the real writer reads has no witness

        // Replaying the same coordinates in a new callback cannot borrow the prior anchor.
        slot.publish(Some(&b));
        assert!(trial_estimate(Source::HostSchedule, &slot, good, good, true, bound).is_none());
        b.points[9][0] = b.points[8][0];
        slot.publish(Some(&b));
        assert!(
            trial_estimate(Source::CallbackPlusBuffer, &slot, good, good, true, bound).is_none()
        );
        b.callback_ns = u64::MAX;
        slot.publish(Some(&b));
        assert!(
            trial_estimate(Source::CallbackPlusBuffer, &slot, good, good, true, bound).is_none()
        );
        slot.publish(None);
        assert!(
            trial_estimate(Source::CallbackPlusBuffer, &slot, good, good, true, bound).is_none()
        );
    }
}

#[derive(Clone, Copy, Debug)]
enum Scenario {
    Ideal,
    RealStarts15msAfterCallback,
    Host20msEarly,
}
#[derive(Debug, Default)]
struct ResultLine {
    intents: u32,
    early: u32,
    worst_after: Option<i64>,
    worst_before: Option<i64>,
}

fn measured_intents(
    wrapper: Wrapper,
    frames: u32,
    rate: u32,
    source: Source,
    profile: Scenario,
) -> ResultLine {
    let good = binding(wrapper);
    let slot = LargeSlot::default();
    let mut candidates = Vec::new();
    let duration = sample_ns(u64::from(frames), rate).unwrap();
    for first in (0..u64::from(rate) * 4).step_by(frames as usize) {
        let b = fixture(first, frames, rate, 2, good);
        slot.publish(Some(&b));
        // The positive anchor and the oracle are supplied separately by the test.
        let actual_start = b.callback_ns
            + match profile {
                Scenario::Ideal => duration,
                Scenario::RealStarts15msAfterCallback => 15 * MS,
                Scenario::Host20msEarly => 110 * MS,
            };
        let scheduled = match profile {
            Scenario::Host20msEarly => actual_start - 20 * MS,
            _ => actual_start,
        };
        let host = fixture_bound(&slot, good, scheduled);
        if let Some(plan) = trial_estimate(source, &slot, good, good, true, host) {
            for (due, row) in plan.due.into_iter().zip(b.points) {
                let offset = row[0] as u64;
                let absolute = b.first_frame + offset;
                // Only an actually staged fixture point can be selected; this
                // offset's latency is measured against separate oracle time.
                candidates.push((
                    due.max(b.callback_ns + 3 * MS),
                    absolute,
                    actual_start + sample_ns(offset, rate).unwrap(),
                ));
            }
        }
    }
    candidates.sort_unstable();
    let mut best = None;
    let mut last = None;
    let mut at = 0;
    let mut result = ResultLine::default();
    for display in 0..60 {
        let poll = 2 * NS + display * NS / 60;
        while at < candidates.len() && candidates[at].0 <= poll {
            let (_, frame, true_at) = candidates[at];
            if best.is_none_or(|(known, _)| frame > known) {
                best = Some((frame, true_at));
            }
            at += 1;
        }
        if let Some((frame, true_at)) = best {
            if last.is_some_and(|old| frame <= old) {
                continue;
            }
            last = Some(frame);
            let delta = (poll + 2 * MS) as i64 - true_at as i64;
            result.intents += 1;
            if delta < 0 {
                result.early += 1;
                result.worst_before = Some(result.worst_before.map_or(delta, |old| old.min(delta)));
            } else {
                result.worst_after = Some(result.worst_after.map_or(delta, |old| old.max(delta)));
            }
        }
    }
    result
}

#[test]
fn n897_writer_clock_matrix_and_oracle_disagreement() {
    // Required candidate comparison matrix, not a writer cadence result.
    for wrapper in [Wrapper::Au, Wrapper::Vst3, Wrapper::Aax] {
        for rate in [44_100, 48_000, 96_000] {
            for frames in [64, 512, 2048, 8192, 16384] {
                for source in [Source::CallbackPlusBuffer, Source::HostSchedule] {
                    for profile in [
                        Scenario::Ideal,
                        Scenario::RealStarts15msAfterCallback,
                        Scenario::Host20msEarly,
                    ] {
                        let e = measured_intents(wrapper, frames, rate, source, profile);
                        if matches!(frames, 2048 | 8192) && matches!(profile, Scenario::Ideal) {
                            assert!(
                                e.intents >= 30
                                    && e.early == 0
                                    && e.worst_after.unwrap() <= 100 * MS as i64
                            );
                        }
                        if (frames, rate) == (8192, 48000) {
                            if source == Source::CallbackPlusBuffer
                                && matches!(profile, Scenario::RealStarts15msAfterCallback)
                            {
                                assert!(e.worst_after.unwrap() > 100 * MS as i64);
                            }
                            if source == Source::HostSchedule
                                && matches!(profile, Scenario::Host20msEarly)
                            {
                                assert!(e.early >= 30 && e.worst_before.unwrap() < 0);
                            }
                        }
                        let ms = |ns: Option<i64>| {
                            ns.map_or("".to_string(), |ns| format!("{:.6}", ns as f64 / MS as f64))
                        };
                        println!("N897\t{wrapper:?}\t{rate}\t{frames}\t{source:?}\t{profile:?}\t{}\t{}\t{}\t{}", e.intents,
                                 e.early, ms(e.worst_after), ms(e.worst_before));
                    }
                }
            }
        }
    }
    assert_eq!(
        measured_intents(Wrapper::Au, 2048, 48000, Source::default(), Scenario::Ideal).intents,
        0
    );
}
