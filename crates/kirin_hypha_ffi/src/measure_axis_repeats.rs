//! Exact, orthogonal L/R and M/S sweep passes. An axis alone is never a
//! matrix. Only scalar frequency bins leave the worker; no PCM crosses into
//! AUTO while the second pass is acquired. Post processing uses the same
//! channel basis for both sides of Y = H X as stereo_transfer.
use super::{
    response::{log_sweep::FREQ, SweepNoiseFloor},
    stereo::{StereoStimulusAxis as Axis, StereoStimulusBasis as Basis, StereoSweepPlan},
    VerifiedTake,
};
use kirin_measure::measure_probe_signal::RESPONSE_FRAMES;

pub type Column = Vec<[f64; 11]>;

pub(super) fn capture(
    takes: &[VerifiedTake],
    axis: Axis,
    rate: u32,
    floor: SweepNoiseFloor,
) -> Option<Column> {
    let [a, b, c] = takes else {
        return None;
    };
    let n = RESPONSE_FRAMES as usize;
    if !floor.is_usable()
        || takes.iter().any(|t| {
            !t.live()
                || t.sealed.channels() != 2
                || t.sealed.sample_rate_hz() != rate
                || t.pre.len() != n
                || t.right.len() != n
                || t.stereo_post.len() != n * 2
        })
    {
        return None;
    }
    let basis = match axis {
        Axis::Left | Axis::Right => Basis::LeftRight,
        _ => Basis::MidSide,
    };
    let plan = StereoSweepPlan::prepare(basis, rate, -18., -18.).ok()?;
    let expected = plan.render_pass_offline(axis).ok()?;
    if expected.len() != n
        || takes.iter().any(|t| {
            expected.iter().enumerate().any(|(i, v)| {
                v[0].to_bits() != t.pre[i].to_bits() || v[1].to_bits() != t.right[i].to_bits()
            })
        })
    {
        return None;
    }
    let column = usize::from(matches!(axis, Axis::Right | Axis::Side));
    // PRE is exactly one axis and the orthogonal axis is exactly zero.
    // With both matched passes the input matrix is diagonal with equal
    // verified amplitudes; the relative determinant is therefore 1/2.
    let quiet = [a, b, c].map(|t| t.quiet_frames(rate).unwrap_or_default());
    let spectra = plan.one_axis(
        axis,
        &expected,
        std::array::from_fn(|i| ([a, b, c][i].stereo_post.as_slice(), quiet[i].as_slice())),
        [a, b, c].map(|t| t.pilot.lag_samples()),
        floor,
        &FREQ,
    )?;
    let mut summary = Vec::with_capacity(FREQ.len());
    for (hz, taps) in spectra {
        let mut row = [0.; 11];
        row[0] = 1.;
        row[1] = hz;
        // one_axis already rejected bins outside the sweep band.
        for j in 0..2 {
            let [Some(x), Some(y), Some(z)] = taps[j ^ column] else {
                continue;
            };
            if [x, y, z].iter().any(|v| v.tail_cut) {
                row[0] += if j == 0 { 64. } else { 128. };
                row[10] = 1.;
                continue;
            }
            let mut db = [x.gain_db, y.gain_db, z.gain_db];
            db.sort_by(f64::total_cmp);
            let ang = |a: f64| (a - x.phase_rad).sin().atan2((a - x.phase_rad).cos());
            let mut phase = [0., ang(y.phase_rad), ang(z.phase_rad)];
            phase.sort_by(f64::total_cmp);
            let gain = [x, y, z].iter().all(|v| v.gain_resolved) && db[2] - db[0] <= 0.1;
            let phase_good = [x, y, z].iter().all(|v| v.phase_resolved)
                && phase[2] - phase[0] <= 0.1_f64.to_radians();
            if gain {
                row[0] += if j == 0 { 2. } else { 4. };
                row[2 + j * 2] = db[1];
            }
            // Bit 16/32 is a witnessed independent phase. Old rows with no
            // new bits are handled by the explicit marker in row[10].
            if phase_good {
                row[0] += if j == 0 { 16. } else { 32. };
                row[3 + j * 2] = x.phase_rad + phase[1];
            }
            row[10] = 1.;
        }
        if row[0] as u32 & 7 == 7 {
            row[0] += 8.;
            row[6] = row[4] - row[2];
        }
        summary.push(row);
    }
    summary
        .iter()
        .any(|r| r[0] as u32 & 2 != 0 || r[0] as u32 & 16 != 0)
        .then_some(summary)
}
