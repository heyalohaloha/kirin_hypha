/// A missing upper bound is encoded by the producer as zero, never a measured dB.
/// The old screen uses the source bound first for a tone. For kind 11 the
/// ordinary value is gain, not distortion, and must not be substituted.
pub(super) fn tone_floor_bound(p: &ResultPoint) -> Option<f64> {
    if p.qualifier != 3 || !matches!(p.kind, 11 | 27 | 28 | 30) {
        return None;
    }
    let source = p.levels[0][0];
    let value = if p.kind == 11 || source < 0. {
        source
    } else {
        p.value
    };
    (value.is_finite() && value < 0.).then_some(value)
}
