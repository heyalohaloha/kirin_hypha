//! 保存する値の丸め。数でない値と、掛けると桁があふれる大きさはそのまま返す。

/// 1 桁丸め。
pub(super) fn round1(v: f64) -> f64 {
    if v.is_finite() && v.abs() <= f64::MAX / 10.0 {
        (v * 10.0).round() / 10.0
    } else {
        v
    }
}

/// 2 桁丸め。
pub(super) fn round2(v: f64) -> f64 {
    if v.is_finite() && v.abs() <= f64::MAX / 100.0 {
        (v * 100.0).round() / 100.0
    } else {
        v
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn round1_handles_negative_and_special() {
        assert_eq!(round1(-1.25), -1.3);
        assert_eq!(round1(0.0), 0.0);
        assert!(round1(f64::NAN).is_nan());
        assert_eq!(round1(f64::INFINITY), f64::INFINITY);
        assert_eq!(round1(f64::MAX), f64::MAX);
    }

    #[test]
    fn round2_handles_negative_and_special() {
        assert_eq!(round2(-1.235), -1.24);
        assert_eq!(round2(0.0), 0.0);
        assert!(round2(f64::NAN).is_nan());
        assert_eq!(round2(f64::MAX), f64::MAX);
    }
}
