// Hypha local extension to MIT-licensed ebur128 0.1.10. See ../HYPHA_FORK.md.
// ITU-R BS.1770-6 Annex 1 Attachment 2, method 2: above 48 kHz the loudness path drops
// everything above 24 kHz with a windowed-sinc FIR before the K weighting. Peaks never pass it.

use std::convert::TryInto;

/// Highest rate that needs no low-pass (Annex 1 was developed at 48 kHz).
const PLAIN_RATE_LIMIT: u32 = 48_000;
const CUTOFF_HZ: f64 = 24_000.0;
/// Frames filtered together; the inner loops run over time so they vectorise.
const BLOCK: usize = 256;
/// Blocks kept in front of the history before it is moved back (amortises the move).
const BLOCKS_PER_BUFFER: usize = 8;
/// Taps at sinc zero crossings come out near 1e-17; anything this small is zero.
const ZERO_TAP: f64 = 1e-12;

/// All coefficients of the low-pass used at `rate` (empty at 48 kHz and below), for audit and
/// tests. Order = round(300 rate / 96 kHz) made even; the 96 kHz case is Table 6 (301 taps,
/// unnormalised like the table).
pub fn loudness_lowpass_coefficients(rate: u32) -> Vec<f64> {
    if rate <= PLAIN_RATE_LIMIT {
        return Vec::new();
    }
    let mut order = (300.0 * f64::from(rate) / 96_000.0).round() as usize;
    order += order % 2;
    let ratio = 2.0 * CUTOFF_HZ / f64::from(rate);
    let half = (order / 2) as f64;
    let step = 2.0 * std::f64::consts::PI / order as f64;
    (0..=order)
        .map(|n| {
            let x = std::f64::consts::PI * ratio * (n as f64 - half);
            let sinc = if x == 0.0 { 1.0 } else { x.sin() / x };
            let w = step * n as f64;
            let window =
                0.35875 - 0.48829 * w.cos() + 0.14128 * (2.0 * w).cos() - 0.01168 * (3.0 * w).cos();
            ratio * sinc * window
        })
        .collect()
}

struct ChannelHistory {
    /// `order` past frames, then the frames that are waiting to be filtered.
    frames: Box<[f64]>,
    /// First frame not filtered yet.
    start: usize,
    /// One past the last stored frame.
    end: usize,
}

pub(crate) struct LowPass {
    order: usize,
    centre: f64,
    /// (offset, coefficient) of the non-zero taps before the centre; each also has a mirror.
    taps: Box<[(usize, f64)]>,
    channels: Box<[ChannelHistory]>,
    output: Box<[f64; BLOCK]>,
}

impl LowPass {
    /// `None` when the rate does not need it. Allocates everything it will ever use.
    pub(crate) fn new(rate: u32, channels: u32) -> Option<Self> {
        let h = loudness_lowpass_coefficients(rate);
        let order = h.len().checked_sub(1)?;
        let taps = h[..order / 2]
            .iter()
            .enumerate()
            .filter(|(_, v)| v.abs() > ZERO_TAP)
            .map(|(n, v)| (n, *v))
            .collect();
        let channels = (0..channels)
            .map(|_| ChannelHistory {
                frames: vec![0.0; order + BLOCKS_PER_BUFFER * BLOCK].into_boxed_slice(),
                start: order,
                end: order,
            })
            .collect();
        Some(Self {
            order,
            centre: h[order / 2],
            taps,
            channels,
            output: Box::new([0.0; BLOCK]),
        })
    }

    pub(crate) fn reset(&mut self) {
        for channel in self.channels.iter_mut() {
            channel.frames.fill(0.0);
            channel.start = self.order;
            channel.end = self.order;
        }
    }

    /// Store one frame of channel `c`; filtered frames go to `emit` in order, at the latest at
    /// `flush`. The output lags the input by `order / 2` frames.
    #[inline]
    pub(crate) fn push(&mut self, c: usize, sample: f64, emit: &mut impl FnMut(f64)) {
        let channel = &mut self.channels[c];
        channel.frames[channel.end] = sample;
        channel.end += 1;
        if channel.end - channel.start == BLOCK {
            self.flush(c, emit);
        }
    }

    pub(crate) fn flush(&mut self, c: usize, emit: &mut impl FnMut(f64)) {
        let channel = &mut self.channels[c];
        let count = channel.end - channel.start;
        if count == 0 {
            return;
        }
        let output = &mut self.output[..count];
        convolve(
            &channel.frames,
            channel.start,
            self.order,
            self.centre,
            &self.taps,
            output,
        );
        output.iter().for_each(|v| emit(*v));
        channel.start = channel.end;
        if channel.end + BLOCK > channel.frames.len() {
            channel
                .frames
                .copy_within(channel.end - self.order..channel.end, 0);
            channel.start = self.order;
            channel.end = self.order;
        }
    }
}

/// Frames summed together in registers: aarch64 has 32 vector registers, x86-64 (SSE2) 16.
const WIDE: usize = if cfg!(target_arch = "aarch64") {
    32
} else {
    16
};
const NARROW: usize = 8;

/// `output[j]` is the filter's value for the frame at `start + j`. Every frame, in a group of
/// lanes or in the remainder, is summed in the same tap order, so block boundaries do not
/// change any bit.
fn convolve(
    frames: &[f64],
    start: usize,
    order: usize,
    centre: f64,
    taps: &[(usize, f64)],
    output: &mut [f64],
) {
    let mut at = start;
    let mut wide = output.chunks_exact_mut(WIDE);
    for group in &mut wide {
        weigh::<WIDE>(frames, at, order, centre, taps, group);
        at += WIDE;
    }
    let mut narrow = wide.into_remainder().chunks_exact_mut(NARROW);
    for group in &mut narrow {
        weigh::<NARROW>(frames, at, order, centre, taps, group);
        at += NARROW;
    }
    for single in narrow.into_remainder() {
        weigh::<1>(
            frames,
            at,
            order,
            centre,
            taps,
            std::slice::from_mut(single),
        );
        at += 1;
    }
}

#[inline(always)]
fn weigh<const N: usize>(
    frames: &[f64],
    at: usize,
    order: usize,
    centre: f64,
    taps: &[(usize, f64)],
    output: &mut [f64],
) {
    let lanes = |first: usize| -> &[f64; N] {
        frames[first..first + N]
            .try_into()
            .expect("N frames were sliced")
    };
    let mut sum = lanes(at - order / 2).map(|x| centre * x);
    for &(i, h) in taps {
        let (a, b) = (lanes(at - i), lanes(at - order + i));
        for l in 0..N {
            sum[l] += h * (a[l] + b[l]);
        }
    }
    output.copy_from_slice(&sum);
}
