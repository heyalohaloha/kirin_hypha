//! Canonical little-endian numeric tables; this is never audio.
use super::mix_display::base64;

pub(super) fn centers(values: &[f64]) -> Option<String> {
    if values.is_empty()
        || !values.iter().all(|x| (20.0..=20_000.0).contains(x))
        || values.windows(2).any(|w| w[0] >= w[1])
    {
        return None;
    }
    Some(base64(
        &values
            .iter()
            .flat_map(|v| v.to_le_bytes())
            .collect::<Vec<_>>(),
    ))
}

pub(super) fn values(values: &[f32], lo: f32, hi: f32) -> Option<String> {
    let mut bytes = Vec::with_capacity(values.len() * 4);
    for &value in values {
        let bits = if value.is_nan() {
            0x7fc0_0000
        } else if !(lo..=hi).contains(&value) {
            return None;
        } else if value == 0.0 {
            0
        } else {
            value.to_bits()
        };
        bytes.extend(bits.to_le_bytes());
    }
    Some(base64(&bytes))
}

pub(super) fn octets(bytes: &[u8]) -> String {
    base64(bytes)
}

pub(super) fn scalar(value: f64, lo: f64, hi: f64) -> Option<Option<f64>> {
    if value.is_nan() {
        Some(None)
    } else if (lo..=hi).contains(&value) {
        Some(Some(if value == 0.0 { 0.0 } else { value }))
    } else {
        None
    }
}
