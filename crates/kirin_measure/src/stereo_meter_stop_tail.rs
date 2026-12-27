//! まだ観測していない音の頭打ちの回数だけを、状態を変えずに数える（停止中の表示用）。
use super::*;

impl StereoMeter {
    pub(crate) fn peek_clip_events(&self, parts: [&[f64]; 2]) -> [u64; MAX_ABI_CHANNELS] {
        let mut open = self.session_clip_open;
        let mut count = [0_u64; MAX_ABI_CHANNELS];
        for frame in parts
            .iter()
            .flat_map(|part| part.chunks_exact(self.channels))
        {
            for channel in 0..self.channels {
                let clipped = frame[channel].abs() >= 1.0;
                if clipped && !open[channel] {
                    count[channel] = count[channel].saturating_add(1);
                }
                open[channel] = clipped;
            }
        }
        count
    }
}
