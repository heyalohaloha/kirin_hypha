use approx::{abs_diff_eq, relative_eq};
use kirin_measure::phase_d::stream::PhaseDResult;

use super::{
    psb_summary_ref, N_MAX_REL, PHASE_D_PARITY_DIRECT_TAIL_CANDIDATES, PSB_ABS_FLOOR, SHARP_EPS,
};

fn phase_d_result_matches_direct_tail(
    res: &kirin_measure::MeasureResult,
    direct: &PhaseDResult,
) -> bool {
    let Some(n_ffi) = res.n_prime_total else {
        return false;
    };
    if !relative_eq!(
        n_ffi,
        direct.loudness,
        max_relative = N_MAX_REL,
        epsilon = PSB_ABS_FLOOR
    ) {
        return false;
    }

    let Some(sh_ffi) = res.sharpness else {
        return false;
    };
    if !abs_diff_eq!(sh_ffi, direct.sharpness, epsilon = SHARP_EPS) {
        return false;
    }

    let Some(np) = res.n_prime else {
        return false;
    };
    if !np
        .iter()
        .zip(direct.n_prime.iter())
        .all(|(&a, &b)| relative_eq!(a, b, max_relative = N_MAX_REL, epsilon = PSB_ABS_FLOOR))
    {
        return false;
    }

    let Some(pb) = res.psb_bark else {
        return false;
    };
    if !pb
        .iter()
        .zip(direct.psb.iter())
        .all(|(&a, &b)| relative_eq!(a, b, max_relative = N_MAX_REL, epsilon = PSB_ABS_FLOOR))
    {
        return false;
    }

    let Some(summary) = res.psb_summary.as_ref() else {
        return false;
    };
    let (ref_low, ref_mid, ref_high) = psb_summary_ref(
        &direct.psb,
        &direct.psb_bark21_24,
        direct.psb_high_ext_15_5k_20k,
    );
    relative_eq!(
        summary.low,
        ref_low,
        max_relative = N_MAX_REL,
        epsilon = 1e-6
    ) && relative_eq!(
        summary.mid,
        ref_mid,
        max_relative = N_MAX_REL,
        epsilon = 1e-6
    ) && relative_eq!(
        summary.high,
        ref_high,
        max_relative = N_MAX_REL,
        epsilon = 1e-6
    )
}

pub(super) fn select_direct_tail_frame<'a>(
    res: &kirin_measure::MeasureResult,
    direct_frames: &'a [PhaseDResult],
) -> Option<(usize, &'a PhaseDResult)> {
    direct_frames
        .iter()
        .enumerate()
        .rev()
        .take(PHASE_D_PARITY_DIRECT_TAIL_CANDIDATES)
        .find(|(_, direct)| phase_d_result_matches_direct_tail(res, direct))
}
