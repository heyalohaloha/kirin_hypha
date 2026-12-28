//! The level of one settled stretch, before and after.
use super::ResponseError;

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct StaticGain {
    pub input_rms_dbfs: f64,
    pub output_rms_dbfs: f64,
    pub gain_db: f64,
}

/// Inputs are the same selected, settled interval, not the entire stepped probe.
pub fn static_gain(source: &[f32], capture: &[f32]) -> Result<StaticGain, ResponseError> {
    if source.len() != capture.len() || source.is_empty() {
        return Err(ResponseError::Invalid);
    }
    // Validate and sum the same observation in one traversal. Validate both
    // sides before reporting a missing power reference on either side.
    let (pre_power, post_power) = source.iter().zip(capture).try_fold(
        (0.0, 0.0),
        |(pre_power, post_power), (&pre, &post)| {
            if !pre.is_finite() || !post.is_finite() {
                return Err(ResponseError::Invalid);
            }
            Ok((
                pre_power + f64::from(pre).powi(2),
                post_power + f64::from(post).powi(2),
            ))
        },
    )?;
    let power_db =
        |sum: f64| (sum > f64::MIN_POSITIVE).then(|| 10.0 * (sum / source.len() as f64).log10());
    let a = power_db(pre_power).ok_or(ResponseError::NoReference)?;
    let b = power_db(post_power).ok_or(ResponseError::NoReference)?;
    Ok(StaticGain {
        input_rms_dbfs: a,
        output_rms_dbfs: b,
        gain_db: b - a,
    })
}
