//! U37: aligned PRE/POST XY points, preserving excursions and direction.
use super::harmonics::InvalidCapture;
use super::intermodulation::supported_capture;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Direction {
    Rising,
    Falling,
}
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct XYPoint {
    pub sample: usize,
    pub pre: f64,
    pub post: f64,
}
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ShapeBin {
    pub count: usize,
    pub post_min: f64,
    pub post_max: f64,
    pub post_mean: f64,
}
#[derive(Debug, Clone, PartialEq)]
pub struct WaveShape {
    pub xy: Vec<XYPoint>,
    pub pre_min: f64,
    pub pre_max: f64,
    /// Rising and falling inputs never share a statistic.
    pub rising: Vec<Option<ShapeBin>>,
    pub falling: Vec<Option<ShapeBin>>,
    pub flat_points: usize,
}

fn add(b: &mut Option<ShapeBin>, v: f64) {
    match b {
        Some(x) => {
            x.count += 1;
            x.post_min = x.post_min.min(v);
            x.post_max = x.post_max.max(v);
            x.post_mean += (v - x.post_mean) / x.count as f64;
        }
        None => {
            *b = Some(ShapeBin {
                count: 1,
                post_min: v,
                post_max: v,
                post_mean: v,
            })
        }
    }
}

/// Use only externally aligned traces from the same capture recipe. We do not
/// estimate delay here: a delay can turn a straight transfer into an XY loop.
/// The XY reduction preserves extrema of each axis while retaining time order.
/// Directional bins use all samples, not just the reduced display points.
pub fn waveshape(
    pre: &[f64],
    post: &[f64],
    alignment_verified: bool,
    pre_slope_floor: f64,
    bins: usize,
    point_budget: usize,
) -> Result<WaveShape, InvalidCapture> {
    let n = pre.len();
    if !alignment_verified
        || n != post.len()
        || !supported_capture(pre)
        || !supported_capture(post)
        || !(4..=512).contains(&bins)
        || !(8..=65536).contains(&point_budget)
        || !pre_slope_floor.is_finite()
        || pre_slope_floor < 0.0
    {
        return Err(InvalidCapture::Shape);
    }
    let lo = pre.iter().copied().fold(f64::INFINITY, f64::min);
    let hi = pre.iter().copied().fold(f64::NEG_INFINITY, f64::max);
    if hi - lo < 1e-10 {
        return Err(InvalidCapture::IncoherentPre);
    }
    let xy_at = |i| XYPoint {
        sample: i,
        pre: pre[i],
        post: post[i],
    };
    let mut xy = Vec::new();
    if n <= point_budget {
        xy.extend((0..n).map(xy_at));
    } else {
        let chunks = (point_budget - 2) / 4;
        xy.push(xy_at(0));
        for k in 0..chunks {
            let left = 1 + k * (n - 2) / chunks;
            let right = 1 + (k + 1) * (n - 2) / chunks;
            let (mut a, mut b, mut c, mut d) = (left, left, left, left);
            for i in left..right {
                if pre[i] < pre[a] {
                    a = i;
                }
                if pre[i] > pre[b] {
                    b = i;
                }
                if post[i] < post[c] {
                    c = i;
                }
                if post[i] > post[d] {
                    d = i;
                }
            }
            let mut indices = [a, b, c, d];
            indices.sort_unstable();
            for i in indices {
                if xy.last().is_none_or(|p| p.sample != i) {
                    xy.push(xy_at(i));
                }
            }
        }
        xy.push(xy_at(n - 1));
    }
    let mut rising = vec![None; bins];
    let mut falling = vec![None; bins];
    let mut flat_points = 1;
    for i in 1..n {
        let d = pre[i] - pre[i - 1];
        let bucket = (((pre[i] - lo) / (hi - lo) * bins as f64) as usize).min(bins - 1);
        let direction = if d > pre_slope_floor {
            Some(Direction::Rising)
        } else if d < -pre_slope_floor {
            Some(Direction::Falling)
        } else {
            None
        };
        match direction {
            Some(Direction::Rising) => add(&mut rising[bucket], post[i]),
            Some(Direction::Falling) => add(&mut falling[bucket], post[i]),
            None => flat_points += 1,
        }
    }
    Ok(WaveShape {
        xy,
        pre_min: lo,
        pre_max: hi,
        rising,
        falling,
        flat_points,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn compressed_trace_preserves_post_excursion_and_time_order() {
        let n = 4096;
        let pre: Vec<_> = (0..n)
            .map(|i| (std::f64::consts::TAU * i as f64 / 64.0).sin())
            .collect();
        let mut post: Vec<_> = pre.iter().map(|v| v.clamp(-0.3, 0.3)).collect();
        post[53] = 2.0;
        let m = waveshape(&pre, &post, true, 1e-12, 16, 64).unwrap();
        assert!(m.xy.len() <= 64);
        assert!(m.xy.iter().any(|p| p.sample == 53 && p.post == 2.0));
        assert!(m.xy.windows(2).all(|p| p[0].sample < p[1].sample));
        assert!(waveshape(&pre, &post, false, 1e-12, 16, 64).is_err());
    }
    #[test]
    fn memory_loop_is_not_averaged_into_the_static_curve() {
        let pre: Vec<_> = (0..64)
            .map(|i| {
                if i < 32 {
                    i as f64 / 31.0
                } else {
                    (63 - i) as f64 / 31.0
                }
            })
            .collect();
        let post: Vec<_> = pre
            .iter()
            .enumerate()
            .map(|(i, v)| v + if i < 32 { 0.1 } else { -0.1 })
            .collect();
        let m = waveshape(&pre, &post, true, 0.0, 8, 64).unwrap();
        let a = m.rising[3].unwrap();
        let b = m.falling[3].unwrap();
        assert!((a.post_mean - b.post_mean - 0.2).abs() < 1e-12);
    }
}
