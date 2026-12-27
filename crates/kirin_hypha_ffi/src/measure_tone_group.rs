//! Non-RT domain-specific controls. Silent input is not a gain measurement.
use super::{double, harmonics, tone, VerifiedTake};

pub(super) fn floor(
    takes: &[VerifiedTake],
    rate: u32,
) -> Option<([f64; 3], harmonics::HarmonicFloor, bool)> {
    let observed = |t: &VerifiedTake| harmonics::silent_rms(t.source(), &t.post, rate);
    let [a, b, c] = takes else {
        return None;
    };
    let reads = [observed(a)?, observed(b)?, observed(c)?];
    let mut floor = reads[0];
    for row in reads {
        floor.bin_rms = floor.bin_rms.max(row.bin_rms);
        floor.residual_rms = floor.residual_rms.max(row.residual_rms);
    }
    let dbfs = reads.map(|v| 20. * v.residual_rms.log10());
    let (low, high) = dbfs
        .iter()
        .fold((f64::INFINITY, f64::NEG_INFINITY), |(lo, hi), &n| {
            (lo.min(n), hi.max(n))
        });
    if !low.is_finite() || !high.is_finite() || high - low > 1.0 {
        return None;
    }
    // Exactly three physical returns. Limit admission is based on
    // observed samples, not a numeric coincidence with the 24-bit floor.
    let zero = silent_windows_all_zero([&a.post, &b.post, &c.post], rate as usize);
    Some((dbfs, floor, zero))
}

fn silent_windows_all_zero(post: [&[f32]; 3], frames: usize) -> bool {
    frames > 0
        && frames.is_multiple_of(4)
        && post
            .iter()
            .all(|p| p.len() == frames && p[frames / 2..].iter().all(|v| *v == 0.))
}
#[cfg(test)]
#[test]
fn only_all_six_actual_windows_prove_the_digital_zero_bound() {
    let mut x = [0_f32; 16];
    let y = [0_f32; 16];
    let z = [0_f32; 16];
    assert!(silent_windows_all_zero([&x, &y, &z], 16));
    x[0] = 0.1;
    assert!(silent_windows_all_zero([&x, &y, &z], 16)); // timing prefix excluded
    x[8] = f32::from_bits(1);
    assert!(!silent_windows_all_zero([&x, &y, &z], 16));
    x[8] = 0.;
    x[15] = 1e-20;
    assert!(!silent_windows_all_zero([&x, &y, &z], 16));
    assert!(!silent_windows_all_zero([&x[..15], &y, &z], 16));
}
pub(super) fn observe(
    takes: &[VerifiedTake],
    rate: u32,
    need_noise: bool,
    floor: Option<harmonics::HarmonicFloor>,
) -> Option<Vec<tone::Harmonics>> {
    if takes.len() != 3 || (need_noise && floor.is_none()) {
        return None;
    }
    let n =
        kirin_measure::measure_offline::harmonic_temporal::harmonic_capture_frames(rate) as usize;
    let bin = (1000. * n as f64 / f64::from(rate)).round() as usize;
    let repeated_exact = takes[0].post == takes[1].post && takes[0].post == takes[2].post;
    let mut reads = Vec::with_capacity(3);
    for t in takes {
        if t.source().len() != n || !t.live() {
            return None;
        }
        let mut a = tone::analyze_captured_tone(
            &double(t.source()),
            &double(&t.post),
            None,
            rate.into(),
            bin,
        )
        .ok()?;
        if need_noise {
            let f = floor?;
            let orders = 64.min((n / 2 - 1) / bin);
            let z = harmonics::coherent_harmonics(&t.post, rate, bin as u32, orders as u16, f)?;
            if (z.fundamental_dbfs - a.post_fundamental_dbfs).abs() > 1e-6 {
                return None;
            }
            a.noise_floor_dbfs = Some(tone::Level::ObservedDb(20. * f.residual_rms.log10()));
            match (a.thdn_db, z.thd_plus_noise?) {
                (tone::Level::ObservedDb(v), harmonics::DistortionDbc::Observed(y))
                    if (v - y).abs() <= 1e-6 => {}
                // THD+N includes the noise. A residual no larger than the
                // silent one is still what was measured with the tone on.
                (_, harmonics::DistortionDbc::AtMost(_)) => (),
                (tone::Level::BelowFloor, _) => (),
                _ => return None,
            }
        }
        let pre = double(t.source());
        let post = double(&t.post);
        if kirin_measure::measure_offline::harmonic_temporal::temporal_window_samples(
            post.len(),
            rate.into(),
            a.fundamental_hz,
        )
        .is_none()
        {
            a.temporal_failure = 7;
            reads.push(a);
            continue;
        }
        let mut temporal = kirin_measure::measure_offline::harmonic_temporal::evidence(
            &post,
            rate.into(),
            a.fundamental_hz,
        );
        let read_window = |slot| {
            kirin_measure::measure_offline::harmonic_steady::window_at(
                &pre,
                &post,
                None,
                rate.into(),
                &a,
                floor.map(|f| (f.bin_rms, f.residual_rms)),
                slot,
                18,
            )
        };
        let w = kirin_measure::measure_offline::harmonic_temporal::temporal_window_samples(
            post.len(),
            rate.into(),
            a.fundamental_hz,
        )?;
        let count = kirin_measure::measure_offline::harmonic_temporal::temporal_window_count(
            post.len(),
            f64::from(rate),
            w,
        )?;
        let mut settled = read_window(count.checked_sub(1)?)?;
        if count < 3 {
            settled.temporal_failure = 7;
        } else {
            let mut all = (0..count - 1).map(read_window).collect::<Option<Vec<_>>>();
            if let Some(ref mut prior) = all {
                let hop = w as f64 / f64::from(rate);
                let pack = |levels: Vec<tone::Level>, sigmas: Vec<Option<f64>>| {
                    let values = levels
                        .into_iter()
                        .map(|l| {
                            if let tone::Level::ObservedDb(x) = l {
                                Some(x)
                            } else {
                                None
                            }
                        })
                        .collect::<Option<Vec<_>>>()?;
                    let sigmas = if repeated_exact {
                        vec![0.; values.len()]
                    } else {
                        sigmas.into_iter().collect::<Option<Vec<_>>>()?
                    };
                    Some((values, sigmas, hop))
                };
                let all_reads = prior
                    .iter()
                    .chain(std::iter::once(&settled))
                    .collect::<Vec<_>>();
                let thdn = if need_noise {
                    pack(
                        all_reads.iter().map(|q| q.thdn_db).collect(),
                        all_reads.iter().map(|q| q.thdn_sigma_db).collect(),
                    )
                } else {
                    None
                };
                let bins = (0..settled.harmonic_sigma_db.len())
                    .map(|i| {
                        let vals = all_reads
                            .iter()
                            .map(|q| q.harmonics.get(i).map(|r| r.post_dbc))
                            .collect::<Option<Vec<_>>>()?;
                        let sig = all_reads
                            .iter()
                            .map(|q| q.harmonic_sigma_db.get(i).copied())
                            .collect::<Option<Vec<_>>>()?;
                        pack(vals, sig)
                    })
                    .collect();
                let all_floor = all_reads
                    .iter()
                    .all(|q| matches!(q.thdn_db, tone::Level::BelowFloor));
                settled.thdn_windows = thdn;
                settled.harmonic_windows = bins;
                if need_noise && settled.thdn_windows.is_none() && !all_floor {
                    settled.temporal_failure = 8;
                }
            } else {
                settled.temporal_failure = 8;
            }
        }
        if repeated_exact {
            if let Some(ref mut ev) = temporal {
                kirin_measure::measure_offline::harmonic_temporal::deterministic_repeat(ev);
            }
        }
        settled.temporal = temporal;
        reads.push(settled);
    }
    Some(reads)
}
