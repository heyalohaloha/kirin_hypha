use super::*;
use kirin_measure::measure_probe_response::static_gain;
const RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];
const BUFFERS: [u32; 8] = [32, 64, 128, 256, 512, 1024, 2048, 4096];

// Compile an offline fixture only. These POD fields are not host
// observations, and no trial, arm, output or result ticket is created.
fn prepared(rate: u32, buffer: u32) -> Prepared {
    let mut p: Prepared = unsafe { std::mem::zeroed() };
    p.pair.pre.host.rate = rate;
    p.pair.pre.host.buffer = buffer;
    p.pair.pre.host.frames = buffer;
    p.pair.pre.host.channels = 2;
    p.pair.post.host = p.pair.pre.host;
    p.pair.plan = 71;
    p
}

fn descriptor(frames: u32, purpose: u32, wave: u32) -> Descriptor {
    Descriptor {
        id: 71,
        seed: 102,
        hz: if wave == 1 { 1000. } else { 0. },
        peak: -18.,
        frames,
        repeats: if purpose == 1 { 3 } else { 1 },
        wave,
        purpose,
        digest: [0; 32],
    }
}

fn complete_takes(tables: usize, schedule: usize, expected: usize) -> bool {
    expected != 0 && tables == expected && schedule == expected
}

#[test]
fn known_chain_fixture_never_skips_an_absent_or_unequal_table() {
    assert!(complete_takes(3, 3, 3));
    assert!(complete_takes(1, 1, 1));
    for (tables, schedule, expected) in [
        (0, 0, 0),
        (0, 3, 3),
        (2, 3, 3),
        (3, 2, 3),
        (3, 0, 3),
        (4, 3, 3),
        (2, 2, 3),
        (0, 1, 1),
    ] {
        assert!(!complete_takes(tables, schedule, expected));
    }
}

fn known_fir_gain(rate: u32) -> f64 {
    let phi = std::f64::consts::TAU * 1000. / f64::from(rate);
    20. * (0.5 * (0.75 + 0.25 * phi.cos()).hypot(0.25 * phi.sin())).log10()
}

// A complete 500-cycle window accumulated as f64 from f32 samples; coefficient
// rounding is far below this fixture band. The nearest wrong rate in the six-rate
// validation matrix is 176400 vs 192000 Hz (0.000161 dB). Pure gain is >0.00087 dB off.
const KNOWN_FIR_GAIN_DB: f64 = 0.0001;

#[test]
fn signal_default_grid_compiles_and_rereads_known_chain_by_rate_buffer() {
    const D: usize = 137;
    for rate in RATES {
        let expected = known_fir_gain(rate);
        // Guard the oracle itself against a falsely permissive acceptance band.
        for wrong in [44_100, 48_000, 88_200, 96_000, 176_400, 192_000] {
            if wrong != rate {
                assert!((known_fir_gain(wrong) - expected).abs() > KNOWN_FIR_GAIN_DB);
            }
        }
        assert!((20. * 0.5_f64.log10() - expected).abs() > KNOWN_FIR_GAIN_DB);
        for buffer in BUFFERS {
            let p = prepared(rate, buffer);
            let q = descriptor(rate, 1, 1).resolve(&p, -1800).unwrap();
            assert!(matches!(q.metric, MetricPlan::Grid(_)));
            assert!(complete_takes(q.tables.len(), q.schedule.len(), 3));
            for (table, take) in q.tables.iter().zip(&q.schedule) {
                assert_eq!(table.rate_hz(), rate);
                assert_eq!(take.interval.start, table.sync_frames());
                let body = &table.samples()[take.interval.clone()];
                assert_eq!(body.len(), rate as usize);
                let mut observed = vec![0.0f32; body.len() + D];
                for i in 1..body.len() {
                    observed[i + D] = 0.5 * (0.75 * body[i] + 0.25 * body[i - 1]);
                }
                // Fixture-only known alignment and settled region. The
                // production pilot and sealed receipts are separate tests.
                let start = rate as usize / 5;
                let end = start + rate as usize / 2;
                let read = static_gain(&body[start..end], &observed[start + D..end + D]).unwrap();
                assert!((read.gain_db - expected).abs() <= KNOWN_FIR_GAIN_DB);
                let gain_only: Vec<f32> = body[start..end].iter().map(|s| s * 0.5).collect();
                let wrong = static_gain(&body[start..end], &gain_only).unwrap();
                assert!((wrong.gain_db - expected).abs() > KNOWN_FIR_GAIN_DB);
            }
        }
    }
}

#[test]
fn signal_level_controls_and_wrong_geometry_never_create_an_alternate_plan() {
    for rate in RATES {
        for buffer in BUFFERS {
            let p = prepared(rate, buffer);
            let aperture = (rate + 5) / 10;
            for wave in [1, 2] {
                let d = descriptor(aperture * 4, 2, wave);
                let q = d.resolve(&p, -1800).unwrap();
                assert!(matches!(q.metric, MetricPlan::Level));
                assert!(complete_takes(q.tables.len(), q.schedule.len(), 1));
                assert_eq!(q.schedule[0].interval.len(), (aperture * 4) as usize);
                for frames in [aperture * 3, aperture * 4 + 1] {
                    assert!(Descriptor { frames, ..d }.resolve(&p, -1800).is_none());
                }
                let mut wrong = p;
                wrong.pair.post.host.buffer = if buffer == 512 { 256 } else { 512 };
                assert!(d.resolve(&wrong, -1800).is_none());
                wrong = p;
                wrong.pair.post.host.rate = if rate == 192_000 { 48_000 } else { 192_000 };
                assert!(d.resolve(&wrong, -1800).is_none());
                wrong = p;
                wrong.pair.post.host.frames = if buffer == 4096 { 4095 } else { buffer + 1 };
                assert!(d.resolve(&wrong, -1800).is_none());
                wrong = p;
                wrong.pair.post.host.channels = 1;
                assert!(d.resolve(&wrong, -1800).is_none());
            }
            let grid = descriptor(rate, 1, 1);
            assert!(Descriptor { hz: 1000.5, ..grid }
                .resolve(&p, -1800)
                .is_none());
            assert!(Descriptor { repeats: 1, ..grid }
                .resolve(&p, -1800)
                .is_none());
            assert!(Descriptor {
                digest: [4; 32],
                ..grid
            }
            .resolve(&p, -1800)
            .is_none());
        }
    }
}

#[test]
fn auto_known_geometry_preserves_mono_peak_stereo_receipts_and_rate_limits() {
    use kirin_measure::measure_auto_inventory::session::{Cell, Family};
    let id = Id::new(71).unwrap();
    let seed = 102;
    for rate in RATES {
        for buffer in BUFFERS {
            let stereo = prepared(rate, buffer);
            let mut mono = stereo;
            mono.pair.pre.host.channels = 1;
            mono.pair.post.host.channels = 1;
            let cell = Cell::Single(Family::TruePeak);
            let compile =
                |p| super::super::auto::Journey::compile(p, 0., seed, id, rate, cell, true, false);
            let (m, mr) = compile(&mono).unwrap_or_else(|_| panic!("mono quarter-rate point"));
            let (s, sr) = compile(&stereo).unwrap_or_else(|_| panic!("stereo quarter-rate point"));
            assert!(matches!(m.metric, MetricPlan::Peak));
            assert!(matches!(s.metric, MetricPlan::Peak));
            assert_eq!(mr.channel, "MONO");
            assert_eq!(sr.channel, "L");
            assert_eq!(mr.frames, sr.frames);
            assert_eq!(mr.frames.get(), u64::from(rate));
            assert_eq!(mr.actual_hz, f64::from(rate) / 4.);
            assert_ne!(mr.program_digest, sr.program_digest);
            assert_eq!(m.schedule.len(), 3);
            assert_eq!(s.schedule.len(), 3);
            for ((ml, sl), (mt, st)) in m
                .tables
                .iter()
                .zip(&s.tables)
                .zip(m.schedule.iter().zip(&s.schedule))
            {
                assert!(ml.right_samples().is_none());
                assert_eq!(mt.interval, 4096..4096 + rate as usize);
                assert_eq!(mt.interval, st.interval);
                assert_eq!(mt.channel, 0);
                assert_eq!(ml.samples(), sl.samples());
                assert!(sl.right_samples().unwrap()[st.interval.clone()]
                    .iter()
                    .all(|&x| x.to_bits() == 0));
            }
            let mut half = mono;
            half.pair.post.host.channels = 2;
            assert!(compile(&half).is_err());
            let old_or_other = Descriptor {
                id: id.get(),
                seed,
                hz: mr.actual_hz,
                peak: 0.,
                frames: rate,
                repeats: 3,
                wave: 0,
                purpose: 14,
                digest: sr.program_digest,
            };
            assert!(old_or_other.resolve(&mono, 0).is_none());
            assert!(old_or_other.resolve(&stereo, 0).is_some());
            let current = Descriptor {
                digest: mr.program_digest,
                ..old_or_other
            };
            assert!(current.resolve(&mono, 0).is_some());
            assert!(current.resolve(&stereo, 0).is_none());
            for family in [
                Family::Left,
                Family::Right,
                Family::Mid,
                Family::Side,
                Family::Loudness,
            ] {
                assert!(super::super::auto::Journey::compile(
                    &mono,
                    0.,
                    seed,
                    id,
                    rate,
                    Cell::Single(family),
                    true,
                    false
                )
                .is_err());
            }
            let high = super::super::auto::Journey::compile(
                &mono,
                0.,
                seed,
                id,
                rate,
                Cell::Gain(60, -1800),
                true,
                false,
            );
            if rate == 44_100 {
                assert_eq!(
                    high.err(),
                    Some("Frequency is outside the measurement band at this sample rate")
                );
            } else {
                assert_eq!(
                    high.unwrap_or_else(|_| panic!("20k point in range"))
                        .1
                        .actual_hz,
                    20_000.
                );
            }
        }
    }
}
