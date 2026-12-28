// Copyright (c) 2011 Jan Kokemüller
// Copyright (c) 2020 Sebastian Dröge <sebastian@centricular.com>
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.

use std::fmt;

use crate::ebur128::Channel;
use crate::utils::Sample;

/// BS.1770 filter and optional sample/true peak measurement context.
pub struct Filter {
    channels: u32,
    /// BS.1770 filter coefficients (numerator).
    b: [f64; 5],
    /// BS.1770 filter coefficients (denominator).
    a: [f64; 5],
    /// One filter state per channel.
    filter_state: Box<[[f64; 5]]>,

    /// Whether to measure sample peak.
    calculate_sample_peak: bool,
    /// Previously measured sample peak.
    sample_peak: Box<[f64]>,

    /// True peak measurement if enabled.
    tp: Option<crate::true_peak::TruePeak>,
    /// Previously measured true peak.
    true_peak: Box<[f64]>,
    /// Hypha: Kirin OS's hop formula (see `use_kirin_os_hop_formula`).
    kirin_os_hop_formula: bool,
    /// Hypha: the low-pass above 48 kHz, in front of the K weighting only (BS.1770-6).
    lowpass: Option<crate::lowpass::LowPass>,
    /// Hypha: the caller turned the low-pass off (see `drop_loudness_lowpass`).
    lowpass_dropped: bool,
}

/// One frame through the two K-weighting stages.
#[inline(always)]
fn k_weight(sample: f64, state: &mut [f64; 5], a: &[f64; 5], b: &[f64; 5]) -> f64 {
    state[0] = sample - a[1] * state[1] - a[2] * state[2] - a[3] * state[3] - a[4] * state[4];
    let out = b[0] * state[0]
        + b[1] * state[1]
        + b[2] * state[2]
        + b[3] * state[3]
        + b[4] * state[4];
    state[4] = state[3];
    state[3] = state[2];
    state[2] = state[1];
    state[1] = state[0];
    out
}

impl fmt::Debug for Filter {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("Filter")
            .field("channels", &self.channels)
            .field("b", &self.b)
            .field("a", &self.a)
            .field("filter_state", &self.filter_state)
            .field("calculate_sample_peak", &self.calculate_sample_peak)
            .field("sample_peak", &self.sample_peak)
            .field("calculate_true_peak", &self.tp.is_some())
            .field("true_peak", &self.true_peak)
            .field("low_pass", &self.lowpass.is_some())
            .finish()
    }
}

/// The RLB stage's denominator [a1, a2] at this rate.
#[allow(non_snake_case)]
fn rlb_denominator(rate: f64) -> [f64; 2] {
    let f0 = 38.13547087602444;
    let Q = 0.5003270373238773;
    let K = f64::tan(std::f64::consts::PI * f0 / rate);
    [
        2.0 * (K * K - 1.0) / (1.0 + K / Q + K * K),
        (1.0 - K / Q + K * K) / (1.0 + K / Q + K * K),
    ]
}

/// Hypha: BS.1770 asks other sample rates for the 48 kHz frequency response. The RLB
/// numerator [1, -2, 1] is not normalised, so its pass-band gain 4 / (1 - a1 + a2) moves
/// with the rate (0.032 dB low at 192 kHz). One factor restores the 48 kHz gain; it is
/// exactly 1 at 48 kHz.
fn rlb_scale(rate: f64) -> f64 {
    let [a1, a2] = rlb_denominator(rate);
    let [b1, b2] = rlb_denominator(48_000.0);
    (1.0 - a1 + a2) / (1.0 - b1 + b2)
}

#[allow(non_snake_case)]
fn filter_coefficients(rate: f64) -> ([f64; 5], [f64; 5]) {
    let f0 = 1681.974450955533;
    let G = 3.999843853973347;
    let Q = 0.7071752369554196;

    let K = f64::tan(std::f64::consts::PI * f0 / rate);
    let Vh = f64::powf(10.0, G / 20.0);
    let Vb = f64::powf(Vh, 0.4996667741545416);

    let mut pb = [0.0, 0.0, 0.0];
    let mut pa = [1.0, 0.0, 0.0];
    let scale = rlb_scale(rate);
    let rb = [scale, -2.0 * scale, scale];
    let mut ra = [1.0, 0.0, 0.0];

    let a0 = 1.0 + K / Q + K * K;
    pb[0] = (Vh + Vb * K / Q + K * K) / a0;
    pb[1] = 2.0 * (K * K - Vh) / a0;
    pb[2] = (Vh - Vb * K / Q + K * K) / a0;
    pa[1] = 2.0 * (K * K - 1.0) / a0;
    pa[2] = (1.0 - K / Q + K * K) / a0;

    [ra[1], ra[2]] = rlb_denominator(rate);

    (
        // Numerator
        [
            pb[0] * rb[0],
            pb[0] * rb[1] + pb[1] * rb[0],
            pb[0] * rb[2] + pb[1] * rb[1] + pb[2] * rb[0],
            pb[1] * rb[2] + pb[2] * rb[1],
            pb[2] * rb[2],
        ],
        // Denominator
        [
            pa[0] * ra[0],
            pa[0] * ra[1] + pa[1] * ra[0],
            pa[0] * ra[2] + pa[1] * ra[1] + pa[2] * ra[0],
            pa[1] * ra[2] + pa[2] * ra[1],
            pa[2] * ra[2],
        ],
    )
}

impl Filter {
    pub fn new(
        rate: u32,
        channels: u32,
        calculate_sample_peak: bool,
        calculate_true_peak: bool,
    ) -> Self {
        assert!(rate > 0);
        assert!(channels > 0);

        let (b, a) = filter_coefficients(rate as f64);

        let tp = if calculate_true_peak {
            crate::true_peak::TruePeak::new(rate, channels)
        } else {
            None
        };

        Filter {
            channels,
            b,
            a,
            filter_state: vec![[0.0; 5]; channels as usize].into_boxed_slice(),
            calculate_sample_peak,
            sample_peak: vec![0.0; channels as usize].into_boxed_slice(),
            tp,
            true_peak: vec![0.0; channels as usize].into_boxed_slice(),
            kirin_os_hop_formula: false,
            lowpass: crate::lowpass::LowPass::new(rate, channels),
            lowpass_dropped: false,
        }
    }

    /// Hypha: Kirin OS's stored hop values use upstream's RLB numerator (no rate
    /// normalisation) and no low-pass above 48 kHz.
    pub fn use_kirin_os_hop_formula(&mut self, rate: u32) {
        let scale = rlb_scale(rate as f64);
        if !self.kirin_os_hop_formula {
            self.b.iter_mut().for_each(|b| *b /= scale);
            self.kirin_os_hop_formula = true;
        }
        self.lowpass = None;
    }

    pub fn kirin_os_hop_formula(&self) -> bool {
        self.kirin_os_hop_formula
    }

    /// Hypha: skips the low-pass of a meter whose loudness is never read (peaks only).
    pub fn drop_loudness_lowpass(&mut self) {
        self.lowpass = None;
        self.lowpass_dropped = true;
    }

    pub fn loudness_lowpass_dropped(&self) -> bool {
        self.lowpass_dropped
    }

    pub fn reset_peaks(&mut self) {
        self.sample_peak.fill(0.0);
        self.true_peak.fill(0.0);
    }

    pub fn reset(&mut self) {
        self.reset_peaks();

        self.filter_state.iter_mut().for_each(|f| f.fill(0.0));
        if let Some(lowpass) = self.lowpass.as_mut() {
            lowpass.reset();
        }

        if let Some(ref mut tp) = self.tp {
            tp.reset();
        }
    }

    pub fn finish_true_peak(&mut self, maxima: &mut [f64]) {
        if let Some(tp) = self.tp.as_mut() {
            Self::finish_peak_filter(tp, self.channels as usize, maxima);
        }
    }

    pub fn finish_true_peak_snapshot(&self, maxima: &mut [f64]) {
        if let Some(mut tp) = self.tp.clone() {
            Self::finish_peak_filter(&mut tp, self.channels as usize, maxima);
        }
    }

    // Clone only the peak FIR delay line. The caller already validates true PCM and frames.
    pub fn finish_true_peak_snapshot_with_f64(&self, frames: &[f64], maxima: &mut [f64]) {
        if let Some(mut tp) = self.tp.clone() {
            let n = self.channels as usize;
            if let Ok(input) = crate::utils::Interleaved::new(frames, n) {
                tp.check_true_peak(input, maxima);
            }
            Self::finish_peak_filter(&mut tp, n, maxima);
        }
    }

    fn finish_peak_filter(tp: &mut crate::true_peak::TruePeak, channels: usize, maxima: &mut [f64]) {
        // Longest supported interpolator uses 24 input frames (2x of the 48-tap filter).
        // Feed only the interpolation tail; never add these frames to K weighting or the gate.
        const TAIL: usize = 24;
        const CAPACITY: usize = TAIL * crate::ebur128::MAX_CHANNELS as usize;
        let silence = [0.0f32; CAPACITY];
        let tail = crate::utils::Interleaved::new(&silence[..TAIL * channels], channels)
            .expect("validated filter channels");
        tp.check_true_peak(tail, maxima);
    }

    pub fn sample_peak(&self) -> &[f64] {
        &self.sample_peak
    }

    pub fn true_peak(&self) -> &[f64] {
        &self.true_peak
    }

    pub fn process<'a, T: Sample + 'a, S: crate::Samples<'a, T>>(
        &mut self,
        src: S,
        dest: &mut [f64],
        dest_index: usize,
        channel_map: &[crate::ebur128::Channel],
    ) {
        assert!(dest.len() % self.channels as usize == 0);
        assert!(channel_map.len() == self.channels as usize);
        assert!(src.channels() == self.channels as usize);
        assert!(self.filter_state.len() == self.channels as usize);

        ftz::with_ftz(|ftz| {
            if self.calculate_sample_peak {
                assert!(self.sample_peak.len() == self.channels as usize);

                for (c, sample_peak) in self.sample_peak.iter_mut().enumerate() {
                    let mut max = 0.0;

                    assert!(c < src.channels());

                    src.foreach_sample(c, |sample| {
                        let v = sample.as_f64_raw().abs();
                        if v > max {
                            max = v;
                        }
                    });

                    max /= T::MAX_AMPLITUDE;
                    if max > *sample_peak {
                        *sample_peak = max;
                    }
                }
            }

            let dest_stride = dest.len() / self.channels as usize;
            assert!(dest_index + src.frames() <= dest_stride);

            for (c, (channel_map, dest)) in
                Iterator::zip(channel_map.iter(), dest.chunks_exact_mut(dest_stride)).enumerate()
            {
                if *channel_map == crate::ebur128::Channel::Unused {
                    continue;
                }

                assert!(c < src.channels());

                let Filter {
                    ref mut filter_state,
                    ref mut lowpass,
                    ref a,
                    ref b,
                    ..
                } = *self;
                let filter_state = &mut filter_state[c];

                if let Some(lowpass) = lowpass {
                    let mut out = dest[dest_index..].iter_mut();
                    let mut weigh = |x: f64| {
                        let y = k_weight(x, filter_state, a, b);
                        if let Some(dest) = out.next() {
                            *dest = y;
                        }
                    };
                    src.foreach_sample(c, |src| {
                        lowpass.push(c, (*src).to_sample::<f64>(), &mut weigh)
                    });
                    lowpass.flush(c, &mut weigh);
                } else {
                    src.foreach_sample_zipped(c, dest[dest_index..].iter_mut(), |src, dest| {
                        *dest = k_weight((*src).to_sample::<f64>(), filter_state, a, b);
                    });
                }

                if ftz.is_none() {
                    for v in filter_state {
                        if v.abs() < f64::EPSILON {
                            *v = 0.0;
                        }
                    }
                }
            }

            if let Some(ref mut tp) = self.tp {
                assert!(self.true_peak.len() == self.channels as usize);
                tp.check_true_peak(src, &mut self.true_peak);
            }
        });
    }

    pub fn seed<'a, T: Sample + 'a, S: crate::Samples<'a, T>>(
        &mut self,
        src: S,
        channel_map: &[crate::ebur128::Channel],
    ) {
        assert!(channel_map.len() == self.channels as usize);
        assert!(src.channels() == self.channels as usize);
        assert!(self.filter_state.len() == self.channels as usize);

        ftz::with_ftz(|ftz| {
            for (c, channel_map) in channel_map.iter().enumerate() {
                if *channel_map == crate::ebur128::Channel::Unused {
                    continue;
                }

                assert!(c < src.channels());

                let Filter {
                    ref mut filter_state,
                    ref mut lowpass,
                    ref a,
                    ref b,
                    ..
                } = *self;
                let filter_state = &mut filter_state[c];
                let mut weigh = |x: f64| {
                    k_weight(x, filter_state, a, b);
                };

                if let Some(lowpass) = lowpass {
                    src.foreach_sample(c, |src| {
                        lowpass.push(c, (*src).to_sample::<f64>(), &mut weigh)
                    });
                    lowpass.flush(c, &mut weigh);
                } else {
                    src.foreach_sample(c, |src| weigh((*src).to_sample::<f64>()));
                }

                if ftz.is_none() {
                    for v in filter_state {
                        if v.abs() < f64::EPSILON {
                            *v = 0.0;
                        }
                    }
                }
            }

            if let Some(ref mut tp) = self.tp {
                assert!(self.true_peak.len() == self.channels as usize);
                tp.seed(src);
            }
        });
    }

    pub fn calc_gating_block(
        frames_per_block: usize,
        audio_data: &[f64],
        audio_data_index: usize,
        channel_map: &[Channel],
    ) -> f64 {
        let mut sum = 0.0;

        let channels = channel_map.len();
        assert!(audio_data.len() % channels == 0);
        let audio_data_stride = audio_data.len() / channels;
        assert!(audio_data_index <= audio_data_stride);

        for (c, (channel, audio_data)) in Iterator::zip(
            channel_map.iter(),
            audio_data.chunks_exact(audio_data_stride),
        )
        .enumerate()
        {
            if *channel == Channel::Unused {
                continue;
            }

            assert!(c < channels);
            assert!(audio_data_index <= audio_data.len());

            let mut channel_sum = 0.0;

            // XXX: Don't use channel_sum += sum() here because that gives slightly different
            // results than the C version because of rounding errors
            if audio_data_index < frames_per_block {
                for frame in &audio_data[..audio_data_index] {
                    channel_sum += *frame * *frame;
                }

                for frame in &audio_data[(audio_data.len() - frames_per_block + audio_data_index)..]
                {
                    channel_sum += *frame * *frame;
                }
            } else {
                for frame in &audio_data[(audio_data_index - frames_per_block)..audio_data_index] {
                    channel_sum += *frame * *frame;
                }
            }

            match channel {
                Channel::LeftSurround
                | Channel::RightSurround
                | Channel::Mp060
                | Channel::Mm060
                | Channel::Mp090
                | Channel::Mm090 => {
                    channel_sum *= 1.41;
                }
                Channel::DualMono => {
                    channel_sum *= 2.0;
                }
                _ => (),
            }

            sum += channel_sum;
        }

        sum /= frames_per_block as f64;

        sum
    }
}

#[cfg(all(
    any(target_arch = "x86", target_arch = "x86_64"),
    target_feature = "sse2"
))]
mod ftz {
    #[cfg(target_arch = "x86")]
    #[allow(deprecated)]
    use std::arch::x86::{_mm_getcsr, _mm_setcsr, _MM_FLUSH_ZERO_ON};
    #[cfg(target_arch = "x86_64")]
    #[allow(deprecated)]
    use std::arch::x86_64::{_mm_getcsr, _mm_setcsr, _MM_FLUSH_ZERO_ON};

    pub struct Ftz(u32);

    impl Ftz {
        #[allow(deprecated)]
        unsafe fn new() -> Self {
            let csr = _mm_getcsr();
            _mm_setcsr(csr | _MM_FLUSH_ZERO_ON);
            Ftz(csr)
        }
    }

    impl Drop for Ftz {
        #[allow(deprecated)]
        fn drop(&mut self) {
            unsafe {
                _mm_setcsr(self.0);
            }
        }
    }

    pub fn with_ftz<F: FnOnce(Option<&Ftz>) -> T, T>(func: F) -> T {
        // Safety: MXCSR is unset in any case when Ftz goes out of scope and the closure also can't
        // mem::forget() it to prevent running the Drop impl.
        unsafe {
            let ftz = Ftz::new();
            func(Some(&ftz))
        }
    }
}

#[cfg(not(any(all(
    any(target_arch = "x86", target_arch = "x86_64"),
    target_feature = "sse2"
)),))]
mod ftz {
    pub enum Ftz {}

    pub fn with_ftz<F: FnOnce(Option<&Ftz>) -> T, T>(func: F) -> T {
        func(None)
    }
}

#[cfg(feature = "c-tests")]
use std::os::raw::c_void;

#[cfg(feature = "c-tests")]
extern "C" {
    pub fn filter_create_c(
        rate: u32,
        channels: u32,
        calculate_sample_peak: i32,
        calculate_true_peak: i32,
    ) -> *mut c_void;
    pub fn filter_reset_peaks_c(filter: *mut c_void);
    pub fn filter_sample_peak_c(filter: *const c_void) -> *const f64;
    pub fn filter_true_peak_c(filter: *const c_void) -> *const f64;
    pub fn filter_process_short_c(
        filter: *mut c_void,
        frames: usize,
        src: *const i16,
        dest: *mut f64,
        channel_map: *const u32,
    );
    pub fn filter_process_int_c(
        filter: *mut c_void,
        frames: usize,
        src: *const i32,
        dest: *mut f64,
        channel_map: *const u32,
    );
    pub fn filter_process_float_c(
        filter: *mut c_void,
        frames: usize,
        src: *const f32,
        dest: *mut f64,
        channel_map: *const u32,
    );
    pub fn filter_process_double_c(
        filter: *mut c_void,
        frames: usize,
        src: *const f64,
        dest: *mut f64,
        channel_map: *const u32,
    );
    pub fn filter_destroy_c(filter: *mut c_void);

    pub fn calc_gating_block_c(
        frames_per_block: usize,
        audio_data: *const f64,
        audio_data_frames: usize,
        audio_data_index: usize,
        channel_map: *const u32,
        channels: usize,
    ) -> f64;
}

#[cfg(feature = "c-tests")]
#[cfg(test)]
mod tests {
    use super::*;
    use crate::tests::Signal;
    use float_eq::assert_float_eq;
    use quickcheck_macros::quickcheck;

    #[allow(clippy::too_many_arguments)]
    fn compare_results(
        calculate_sample_peak: bool,
        calculate_true_peak: bool,
        sp: &[f64],
        tp: &[f64],
        sp_c: &[f64],
        tp_c: &[f64],
        data_out: &[f64],
        data_out_c: &[f64],
    ) {
        if calculate_sample_peak {
            for (i, (r, c)) in sp.iter().zip(sp_c.iter()).enumerate() {
                assert_float_eq!(
                    *r,
                    *c,
                    ulps <= 2,
                    "Rust and C implementation differ at sample peak {}",
                    i
                );
            }
        }

        if calculate_true_peak {
            for (i, (r, c)) in tp.iter().zip(tp_c.iter()).enumerate() {
                assert_float_eq!(
                    *r,
                    *c,
                    // For a performance-boost, filter is defined as f32, causing slightly lower precision
                    abs <= 0.000004,
                    "Rust and C implementation differ at true peak {}",
                    i
                );
            }
        }

        for (i, (r, c)) in data_out.iter().zip(data_out_c.iter()).enumerate() {
            assert_float_eq!(
                *r,
                *c,
                ulps <= 2,
                "Rust and C implementation differ at sample {}",
                i
            );
        }
    }

    #[quickcheck]
    fn compare_c_impl_i16(
        signal: Signal<i16>,
        calculate_sample_peak: bool,
        calculate_true_peak: bool,
    ) {
        // Maximum of 400ms but our input is up to 5000ms, so distribute it evenly
        // by shrinking accordingly.
        let frames = signal.data.len() / signal.channels as usize;
        let frames = std::cmp::min(2 * frames / 25, 4 * ((signal.rate as usize + 5) / 10));

        let mut data_out = vec![0.0f64; frames * signal.channels as usize];
        let mut data_out_c = vec![0.0f64; frames * signal.channels as usize];

        let channel_map_c = vec![1; signal.channels as usize];
        let channel_map = vec![Channel::Left; signal.channels as usize];

        let (sp, tp) = {
            let mut f = Filter::new(
                signal.rate,
                signal.channels,
                calculate_sample_peak,
                calculate_true_peak,
            );
            f.drop_loudness_lowpass(); // the C reference has none

            let mut data_out_tmp = vec![0.0f64; frames * signal.channels as usize];

            f.process(
                crate::Interleaved::new(
                    &signal.data[..(frames * signal.channels as usize)],
                    signal.channels as usize,
                )
                .unwrap(),
                &mut data_out_tmp,
                0,
                &channel_map,
            );

            for (c, src) in data_out_tmp.chunks_exact(frames).enumerate() {
                for (i, src) in src.iter().enumerate() {
                    data_out[i * signal.channels as usize + c] = *src;
                }
            }

            (Vec::from(f.sample_peak()), Vec::from(f.true_peak()))
        };

        let (sp_c, tp_c) = unsafe {
            use std::slice;

            let f = filter_create_c(
                signal.rate,
                signal.channels,
                i32::from(calculate_sample_peak),
                i32::from(calculate_true_peak),
            );
            filter_process_short_c(
                f,
                frames,
                signal.data[..(frames * signal.channels as usize)].as_ptr(),
                data_out_c.as_mut_ptr(),
                channel_map_c.as_ptr(),
            );

            let sp = Vec::from(slice::from_raw_parts(
                filter_sample_peak_c(f),
                signal.channels as usize,
            ));
            let tp = Vec::from(slice::from_raw_parts(
                filter_true_peak_c(f),
                signal.channels as usize,
            ));
            filter_destroy_c(f);
            (sp, tp)
        };

        compare_results(
            calculate_sample_peak,
            calculate_true_peak,
            &sp,
            &tp,
            &sp_c,
            &tp_c,
            &data_out,
            &data_out_c,
        );
    }

    #[quickcheck]
    fn compare_c_impl_i32(
        signal: Signal<i32>,
        calculate_sample_peak: bool,
        calculate_true_peak: bool,
    ) {
        // Maximum of 400ms but our input is up to 5000ms, so distribute it evenly
        // by shrinking accordingly.
        let frames = signal.data.len() / signal.channels as usize;
        let frames = std::cmp::min(2 * frames / 25, 4 * ((signal.rate as usize + 5) / 10));

        let mut data_out = vec![0.0f64; frames * signal.channels as usize];
        let mut data_out_c = vec![0.0f64; frames * signal.channels as usize];

        let channel_map_c = vec![1; signal.channels as usize];
        let channel_map = vec![Channel::Left; signal.channels as usize];

        let (sp, tp) = {
            let mut f = Filter::new(
                signal.rate,
                signal.channels,
                calculate_sample_peak,
                calculate_true_peak,
            );
            f.drop_loudness_lowpass(); // the C reference has none

            let mut data_out_tmp = vec![0.0f64; frames * signal.channels as usize];

            f.process(
                crate::Interleaved::new(
                    &signal.data[..(frames * signal.channels as usize)],
                    signal.channels as usize,
                )
                .unwrap(),
                &mut data_out_tmp,
                0,
                &channel_map,
            );

            for (c, src) in data_out_tmp.chunks_exact(frames).enumerate() {
                for (i, src) in src.iter().enumerate() {
                    data_out[i * signal.channels as usize + c] = *src;
                }
            }

            (Vec::from(f.sample_peak()), Vec::from(f.true_peak()))
        };

        let (sp_c, tp_c) = unsafe {
            use std::slice;

            let f = filter_create_c(
                signal.rate,
                signal.channels,
                i32::from(calculate_sample_peak),
                i32::from(calculate_true_peak),
            );
            filter_process_int_c(
                f,
                frames,
                signal.data[..(frames * signal.channels as usize)].as_ptr(),
                data_out_c.as_mut_ptr(),
                channel_map_c.as_ptr(),
            );

            let sp = Vec::from(slice::from_raw_parts(
                filter_sample_peak_c(f),
                signal.channels as usize,
            ));
            let tp = Vec::from(slice::from_raw_parts(
                filter_true_peak_c(f),
                signal.channels as usize,
            ));
            filter_destroy_c(f);
            (sp, tp)
        };

        compare_results(
            calculate_sample_peak,
            calculate_true_peak,
            &sp,
            &tp,
            &sp_c,
            &tp_c,
            &data_out,
            &data_out_c,
        );
    }

    #[quickcheck]
    fn compare_c_impl_f32(
        signal: Signal<f32>,
        calculate_sample_peak: bool,
        calculate_true_peak: bool,
    ) {
        // Maximum of 400ms but our input is up to 5000ms, so distribute it evenly
        // by shrinking accordingly.
        let frames = signal.data.len() / signal.channels as usize;
        let frames = std::cmp::min(2 * frames / 25, 4 * ((signal.rate as usize + 5) / 10));

        let mut data_out = vec![0.0f64; frames * signal.channels as usize];
        let mut data_out_c = vec![0.0f64; frames * signal.channels as usize];

        let channel_map_c = vec![1; signal.channels as usize];
        let channel_map = vec![Channel::Left; signal.channels as usize];

        let (sp, tp) = {
            let mut f = Filter::new(
                signal.rate,
                signal.channels,
                calculate_sample_peak,
                calculate_true_peak,
            );
            f.drop_loudness_lowpass(); // the C reference has none

            let mut data_out_tmp = vec![0.0f64; frames * signal.channels as usize];

            f.process(
                crate::Interleaved::new(
                    &signal.data[..(frames * signal.channels as usize)],
                    signal.channels as usize,
                )
                .unwrap(),
                &mut data_out_tmp,
                0,
                &channel_map,
            );

            for (c, src) in data_out_tmp.chunks_exact(frames).enumerate() {
                for (i, src) in src.iter().enumerate() {
                    data_out[i * signal.channels as usize + c] = *src;
                }
            }

            (Vec::from(f.sample_peak()), Vec::from(f.true_peak()))
        };

        let (sp_c, tp_c) = unsafe {
            use std::slice;

            let f = filter_create_c(
                signal.rate,
                signal.channels,
                i32::from(calculate_sample_peak),
                i32::from(calculate_true_peak),
            );
            filter_process_float_c(
                f,
                frames,
                signal.data[..(frames * signal.channels as usize)].as_ptr(),
                data_out_c.as_mut_ptr(),
                channel_map_c.as_ptr(),
            );

            let sp = Vec::from(slice::from_raw_parts(
                filter_sample_peak_c(f),
                signal.channels as usize,
            ));
            let tp = Vec::from(slice::from_raw_parts(
                filter_true_peak_c(f),
                signal.channels as usize,
            ));
            filter_destroy_c(f);
            (sp, tp)
        };

        compare_results(
            calculate_sample_peak,
            calculate_true_peak,
            &sp,
            &tp,
            &sp_c,
            &tp_c,
            &data_out,
            &data_out_c,
        );
    }

    #[quickcheck]
    fn compare_c_impl_f64(
        signal: Signal<f64>,
        calculate_sample_peak: bool,
        calculate_true_peak: bool,
    ) {
        // Maximum of 400ms but our input is up to 5000ms, so distribute it evenly
        // by shrinking accordingly.
        let frames = signal.data.len() / signal.channels as usize;
        let frames = std::cmp::min(2 * frames / 25, 4 * ((signal.rate as usize + 5) / 10));

        let mut data_out = vec![0.0f64; frames * signal.channels as usize];
        let mut data_out_c = vec![0.0f64; frames * signal.channels as usize];

        let channel_map_c = vec![1; signal.channels as usize];
        let channel_map = vec![Channel::Left; signal.channels as usize];

        let (sp, tp) = {
            let mut f = Filter::new(
                signal.rate,
                signal.channels,
                calculate_sample_peak,
                calculate_true_peak,
            );
            f.drop_loudness_lowpass(); // the C reference has none

            let mut data_out_tmp = vec![0.0f64; frames * signal.channels as usize];

            f.process(
                crate::Interleaved::new(
                    &signal.data[..(frames * signal.channels as usize)],
                    signal.channels as usize,
                )
                .unwrap(),
                &mut data_out_tmp,
                0,
                &channel_map,
            );

            for (c, src) in data_out_tmp.chunks_exact(frames).enumerate() {
                for (i, src) in src.iter().enumerate() {
                    data_out[i * signal.channels as usize + c] = *src;
                }
            }

            (Vec::from(f.sample_peak()), Vec::from(f.true_peak()))
        };

        let (sp_c, tp_c) = unsafe {
            use std::slice;

            let f = filter_create_c(
                signal.rate,
                signal.channels,
                i32::from(calculate_sample_peak),
                i32::from(calculate_true_peak),
            );
            filter_process_double_c(
                f,
                frames,
                signal.data[..(frames * signal.channels as usize)].as_ptr(),
                data_out_c.as_mut_ptr(),
                channel_map_c.as_ptr(),
            );

            let sp = Vec::from(slice::from_raw_parts(
                filter_sample_peak_c(f),
                signal.channels as usize,
            ));
            let tp = Vec::from(slice::from_raw_parts(
                filter_true_peak_c(f),
                signal.channels as usize,
            ));
            filter_destroy_c(f);
            (sp, tp)
        };

        compare_results(
            calculate_sample_peak,
            calculate_true_peak,
            &sp,
            &tp,
            &sp_c,
            &tp_c,
            &data_out,
            &data_out_c,
        );
    }

    #[derive(Clone, Debug)]
    struct GatingBlock {
        frames_per_block: usize,
        audio_data: Vec<f64>,
        audio_data_index: usize,
        channels: u32,
    }

    impl quickcheck::Arbitrary for GatingBlock {
        fn arbitrary<G: quickcheck::Gen>(g: &mut G) -> Self {
            use rand::Rng;

            let channels = g.gen_range(1, 16);

            let rate = 48_000;

            let samples_in_100ms = (rate + 5) / 10;
            let (frames_per_block, window) = if g.gen() {
                (4 * samples_in_100ms, 400)
            } else {
                (30 * samples_in_100ms, 3000)
            };

            let mut audio_data_frames = rate * window / 1000;
            if audio_data_frames % samples_in_100ms != 0 {
                // round up to multiple of samples_in_100ms
                audio_data_frames =
                    (audio_data_frames + samples_in_100ms) - (audio_data_frames % samples_in_100ms);
            }

            let mut audio_data = vec![0.0; audio_data_frames * channels as usize];
            for v in &mut audio_data {
                *v = g.gen_range(-1.0, 1.0);
            }

            let audio_data_index = g.gen_range(0, audio_data_frames) * channels as usize;

            GatingBlock {
                frames_per_block,
                audio_data,
                audio_data_index,
                channels,
            }
        }
    }

    fn default_channel_map_c(channels: u32) -> Vec<u32> {
        match channels {
            4 => vec![1, 2, 4, 5],
            5 => vec![1, 2, 3, 4, 5],
            _ => {
                let mut v = vec![0; channels as usize];

                let set_channels = std::cmp::min(channels as usize, 6);
                v[0..set_channels].copy_from_slice(&[1, 2, 3, 0, 4, 5][..set_channels]);

                v
            }
        }
    }

    #[quickcheck]
    fn compare_c_impl_calc_gating_block(block: GatingBlock) {
        let channel_map = crate::ebur128::default_channel_map(block.channels);
        let channel_map_c = default_channel_map_c(block.channels);

        let energy = {
            let mut audio_data = vec![0.0; block.audio_data.len()];

            let frames = block.audio_data.len() / block.channels as usize;
            for (c, dest) in audio_data.chunks_exact_mut(frames).enumerate() {
                for (i, dest) in dest.iter_mut().enumerate() {
                    *dest = block.audio_data[i * block.channels as usize + c];
                }
            }

            Filter::calc_gating_block(
                block.frames_per_block,
                &audio_data,
                block.audio_data_index / block.channels as usize,
                &channel_map,
            )
        };

        let energy_c = unsafe {
            calc_gating_block_c(
                block.frames_per_block,
                block.audio_data.as_ptr(),
                block.audio_data.len() / block.channels as usize,
                block.audio_data_index,
                channel_map_c.as_ptr(),
                block.channels as usize,
            )
        };

        assert_float_eq!(energy, energy_c, ulps <= 2);
    }
}
