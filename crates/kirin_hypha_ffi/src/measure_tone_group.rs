//! Non-RT domain-specific controls. Silent input is not a gain measurement.
use super::{double, harmonics, tone, VerifiedTake};

pub(super) fn floor(
    takes: &[VerifiedTake],
    rate: u32,
) -> Option<([f64; 3], harmonics::HarmonicFloor)> {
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
    Some((dbfs, floor))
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
    let n = 65536;
    let bin = (1000. * n as f64 / f64::from(rate)).round() as usize;
    let mut reads = Vec::with_capacity(3);
    for t in takes {
        if t.source().len() != n || !t.live() {
            return None;
        }
        let mut a = tone::analyze_coherent_tone(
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
                    if (v - y).abs() <= 1e-6 =>
                {
                    ()
                }
                (_, harmonics::DistortionDbc::AtMost(_)) => a.thdn_db = tone::Level::BelowFloor,
                (tone::Level::BelowFloor, _) => (),
                _ => return None,
            }
        }
        reads.push(a);
    }
    Some(reads)
}
