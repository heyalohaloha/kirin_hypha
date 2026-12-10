/// Perceptual Spectral Balance 要約（low / mid / high）。
///
/// Kirin-original metric。
///
/// - low  : Bark 1–8   ISO 532-1 specific loudness 由来 [dB]   (~20 Hz–920 Hz)
/// - mid  : Bark 9–16  ISO 532-1 specific loudness 由来 [dB]   (~920 Hz–3400 Hz)
/// - high : Bark 21–24 + 15.5k–20kHz **FFT エネルギー由来** [dB] (5800 Hz–20000 Hz)
///
/// **重要**: high の意味論は C-3 で変更された。旧仕様 (Bark 17–20 specific loudness)
/// は廃止し、並存させない。high のみ FFT power → 10·log10 で dB 化しているため、
/// low/mid (sone/Bark 由来) と数値の order が異なる場合がある。
/// 比較・加算する際は単位が異なることに注意。
///
/// ISO 532-1 由来のフィールド (n_prime[20] / psb_bark[20] / sharpness / n_prime_total)
/// は引き続き Bark 1–20 specific loudness ベースで C-3 では変更されない。
#[derive(Debug, Clone, Default)]
pub struct PsbSummary {
    /// Bark 1–8 specific loudness sum (sone/Bark) → dB
    pub low: f64,
    /// Bark 9–16 specific loudness sum (sone/Bark) → dB
    pub mid: f64,
    /// Bark 21–24 + 15.5k–20kHz FFT energy (linear power) → dB
    pub high: f64,
}
