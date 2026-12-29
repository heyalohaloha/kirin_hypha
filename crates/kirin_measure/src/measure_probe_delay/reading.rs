//! What three takes of one path say about its delay.
use super::{same_path_takes, DelayError, PilotTake};
use crate::measure_presentation::repeats::subtraction_roundoff;

/// What three takes of one path say about its delay.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct DelayReading {
    /// Where the takes are cut and compared; not by itself "the delay".
    pub middle: f64,
    /// Smallest and largest arrival seen, second arrivals included.
    pub low: f64,
    pub high: f64,
    /// Some take held two arrivals of comparable strength.
    pub two_arrivals: bool,
    pub frequency_varying: bool,
    pub frequency_unread: bool,
    /// Every take proved its fraction of a sample. Otherwise only whole
    /// samples are to be said.
    pub fraction_held: bool,
}

impl DelayReading {
    /// One number only when every take agrees to under one sample and no
    /// second arrival competes with it.
    pub fn single(&self) -> Option<f64> {
        let spread = self.high - self.low + subtraction_roundoff(self.low, self.high, 1.0);
        (!self.two_arrivals && !self.frequency_varying && !self.frequency_unread && spread < 1.0)
            .then_some(self.middle)
    }
}

/// A second path stands at the same distance in every take; what hiss leaves in
/// the size of one take does not. Takes that show it by themselves are left out.
fn held_by_size(takes: &[PilotTake; 3]) -> bool {
    let within = f64::from(takes[0].rate_hz) * 50.0e-6;
    let mut seen = [f64::INFINITY, f64::NEG_INFINITY];
    takes
        .iter()
        .filter(|take| take.delay.two_arrivals.is_none())
        .all(|take| {
            let Some([first, second]) = take.by_size else {
                return false;
            };
            let behind = (second - first) as f64;
            seen = [seen[0].min(behind), seen[1].max(behind)];
            seen[1] - seen[0] <= within
        })
}

/// How far apart the bands of one take may arrive and still be one delay: the
/// same 10.4 microseconds at every rate, and never under half a sample. The
/// pilot is a fixed number of samples, so at 192 kHz it holds only four turns
/// of 200 Hz and cannot tell half a sample there.
pub(super) fn bands_apart(rate: u32) -> f64 {
    (f64::from(rate) / 96_000.0).max(0.5)
}

/// The takes must pass as one unchanged path (`same_path_takes`); what can be
/// stated about its delay is the stricter `DelayReading::single`.
pub fn delay_reading(takes: [PilotTake; 3]) -> Result<DelayReading, DelayError> {
    let middle = same_path_takes(takes)?;
    let mut read = DelayReading {
        middle,
        low: f64::INFINITY,
        high: f64::NEG_INFINITY,
        two_arrivals: false,
        frequency_varying: false,
        frequency_unread: false,
        fraction_held: takes.iter().all(|take| take.delay.fraction_held),
    };
    let mut band_low = f64::INFINITY;
    let mut band_high = f64::NEG_INFINITY;
    // The part of the spread, around its own arrival, that every take repeats.
    let mut every = [f64::NEG_INFINITY, f64::INFINITY];
    let mut wide = 0;
    let mut noisy = false;
    let apart = bands_apart(takes[0].rate_hz);
    let held = held_by_size(&takes);
    for take in takes {
        let two = take.delay.two_arrivals.or(take.by_size.filter(|_| held));
        read.two_arrivals |= two.is_some();
        // With two arrivals the range is theirs, not the point between them.
        let lags = two.map_or([take.delay.lag_samples; 2], |lags| {
            lags.map(|lag| lag as f64)
        });
        for lag in lags {
            read.low = read.low.min(lag);
            read.high = read.high.max(lag);
        }
        // One band counted beside a range: the readings are too scattered.
        let unsure = take.delay.frequency_bands < 2;
        noisy |= unsure && take.delay.frequency_range.is_some();
        read.frequency_unread |= unsure && take.delay.frequency_range.is_none();
        if let Some([low, high]) = take.delay.frequency_range {
            band_low = band_low.min(low);
            band_high = band_high.max(high);
            wide += u8::from(high - low > apart);
            every = [
                every[0].max(low - take.delay.lag_samples),
                every[1].min(high - take.delay.lag_samples),
            ];
        }
    }
    // A path that delays its bands apart does so in every take. Hum and noise
    // do not repeat: they leave the delay unread, not "different by frequency".
    read.frequency_varying = wide == 3 && every[1] - every[0] > apart;
    read.frequency_unread |= (wide > 0 || noisy) && !read.frequency_varying;
    if read.frequency_varying && !read.two_arrivals && !read.frequency_unread {
        read.low = band_low;
        read.high = band_high;
    }
    Ok(read)
}
