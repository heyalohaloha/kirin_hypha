// Non-RT exact digital-silence evidence. No audio modification, allocation or
// default level. The caller must supply same-take sealed PRE/POST and expected
// excitation bits, after all existing ownership/coverage checks passed.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub(crate) struct SilentChannelProof(u8);
impl SilentChannelProof {
    pub(crate) fn from_capture(
        expected: u8,
        pre: [Option<&[f32]>; 2],
        post: &[f32],
        channels: usize,
        complete: bool,
    ) -> Self {
        if !complete
            || !(1..=2).contains(&channels)
            || post.is_empty()
            || !post.len().is_multiple_of(channels)
            || !post.iter().all(|s| s.is_finite())
        {
            return Self(0);
        }
        let mut bits = 0;
        for (ch, lane) in pre.iter().enumerate().take(channels) {
            let Some(source) = *lane else { continue };
            if expected & (1 << ch) == 0
                || source.is_empty()
                || !source.iter().all(|s| s.is_finite())
                || !source.iter().any(|&s| s != 0.0)
            {
                continue;
            }
            if post.iter().skip(ch).step_by(channels).all(|&s| s == 0.0) {
                bits |= 1 << ch;
            }
        }
        Self(bits)
    }
    #[cfg(test)] // 製品は measure_product_body.rs で take ごとに重ねる。
    pub(crate) fn all_takes(takes: &[Self], expected: usize) -> Self {
        if expected == 0 || takes.len() != expected {
            return Self(0);
        }
        Self(takes.iter().fold(3, |mask, x| mask & x.0))
    }
    // 0 is the ordinary existing reason. These internal bits do not enter JSON.
    pub(crate) fn mask(self) -> u8 {
        self.0
    }
}
#[cfg(test)]
#[path = "measure_silent_channel_proof_tests.rs"]
mod tests;
