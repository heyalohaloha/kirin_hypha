//! Non-RT Schroeder decay of an independently aligned impulse observation.
//! No signal generation, filtering, acquisition, or unsupported RT60 estimate.

const MINUS_30_DB_RATIO: f64 = 0.001;
const MAX_WINDOW_SECONDS: usize = 6;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct DecayCrossingBounds {
    /// First 1 ms grid step at which the observed energy could reach −30 dB.
    pub earliest_ms: u32,
    /// First grid step proven below that value even with the omitted tail.
    pub latest_ms: u32,
}

/// The slice starts at the proven main arrival and ends before the next
/// excitation, with the relevant band already isolated. The caller must
/// supply a conservative, independent bound for omitted tail energy, in the
/// same sum-of-squares units as these samples. Zero is only for a proven
/// hard-ending impulse. Unknown bounds must not be substituted with zero.
/// A truncated window alone cannot make a measured decay; both bounds have
/// to cross while the observation still has a sample at that grid point.
pub fn schroeder_minus_30_ms(
    observed: &[f32],
    sample_rate_hz: u32,
    omitted_energy_upper: f64,
) -> Option<DecayCrossingBounds> {
    if !(8_000..=384_000).contains(&sample_rate_hz)
        || observed.len() < sample_rate_hz.div_ceil(500) as usize
        || observed.len() > MAX_WINDOW_SECONDS * sample_rate_hz as usize
        || !omitted_energy_upper.is_finite()
        || omitted_energy_upper < 0.0
        || observed.iter().any(|value| !value.is_finite())
    {
        return None;
    }

    let rate = u64::from(sample_rate_hz);
    let last_ms = (observed.len() as u64 - 1) * 1_000 / rate;
    let mut bins = Vec::with_capacity(last_ms as usize + 1);
    let mut end = observed.len();
    let mut tail_energy = 0.0;
    for ms in (0..=last_ms).rev() {
        let first = ((ms * rate + 500) / 1_000) as usize;
        for &sample in &observed[first..end] {
            tail_energy += f64::from(sample).powi(2);
        }
        bins.push((ms as u32, tail_energy));
        end = first;
    }
    if tail_energy <= 0.0 {
        return None;
    }

    // For observed residual E and total T, a missing tail U increases the
    // normalized residual from E/T to (E+U)/(T+U). Solve the latter inequality
    // without constructing a large T+U or extrapolating a noise floor.
    let optimistic = MINUS_30_DB_RATIO * tail_energy;
    let pessimistic = optimistic - (1.0 - MINUS_30_DB_RATIO) * omitted_energy_upper;
    if pessimistic < 0.0 {
        return None;
    }
    let crossing = |threshold| {
        bins.iter()
            .rev()
            .find_map(|&(ms, residual)| (residual <= threshold).then_some(ms))
    };
    Some(DecayCrossingBounds {
        earliest_ms: crossing(optimistic)?,
        latest_ms: crossing(pessimistic)?,
    })
}
