//! The three low-frequency takes of the FULL list. One definition of where each
//! part lies, shared by the generator and by the analysis of the returned audio.
use crate::measure_auto_inventory::session::Family;
use std::ops::Range;

/// Primes above 7 share no factor with the usual host rates, so a product folded
/// about such a rate cannot land on a harmonic of one of these tones.
pub const HARMONIC_TONES_HZ: [u32; 4] = [41, 61, 101, 157];
pub const HARMONIC_PEAK_DBFS: f64 = -12.0;
pub const LOW_HZ: u32 = 60;
pub const HIGH_HZ: u32 = 5_000;
pub const LOW_PEAK_DBFS: f64 = -12.0;
pub const HIGH_PEAK_DBFS: f64 = -32.0;
pub const STEP_LOW_DBFS: f64 = -30.0;
pub const STEP_HIGH_DBFS: f64 = -12.0;

/// One part of a body, and the settled window read inside it (body frames).
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Part {
    pub all: Range<usize>,
    pub window: Range<usize>,
}
fn part(start: usize, lead: usize, window: usize) -> Part {
    Part {
        all: start..start + lead + window,
        window: start + lead..start + lead + window,
    }
}

/// The quiet part, then one part per tone. Every window is one second, so an
/// integer frequency is a whole number of cycles in it.
pub fn harmonic_parts(rate: u32) -> [Part; 5] {
    let second = rate as usize;
    let mut parts = [(); 5].map(|_| part(0, second / 10, second));
    let mut at = parts[0].all.end;
    for (slot, hz) in parts.iter_mut().skip(1).zip(HARMONIC_TONES_HZ) {
        // About 150 ms of the same tone before the window, ending on a cycle.
        let cycles = (hz * 3).div_ceil(20);
        let lead = (f64::from(rate) * f64::from(cycles) / f64::from(hz)).round() as usize;
        *slot = part(at, lead, second);
        at = slot.all.end;
    }
    parts
}

/// High tone alone, low tone alone, both: the same grid inside each part.
pub fn modulation_parts(rate: u32) -> [Part; 3] {
    let second = rate as usize;
    let length = second / 2 + second;
    [0, 1, 2].map(|i| part(i * length, second / 2, second))
}

/// Low, high, low again. A window here is the whole part.
pub fn step_parts(rate: u32) -> [Range<usize>; 3] {
    let r = rate as usize;
    let high = r;
    let back = high + r * 3 / 2;
    [0..high, high..back, back..back + r * 5 / 2]
}

pub struct LowWave {
    pub name: &'static str,
    pub samples: Vec<f32>,
    pub parts: Vec<Range<usize>>,
    pub peak_dbfs: f64,
    pub hz: f64,
}

fn amplitude(db: f64) -> f64 {
    10_f64.powf(db / 20.)
}

/// `None` when the family is not one of the three, or the rate cannot carry it.
pub fn build(family: Family, rate: u32) -> Option<LowWave> {
    let fs = f64::from(rate);
    let sine = |hz: u32, n: usize| (std::f64::consts::TAU * f64::from(hz) * n as f64 / fs).sin();
    let (name, parts, peak_dbfs, hz, samples) = match family {
        Family::LowHarmonics => {
            let parts = harmonic_parts(rate);
            let mut data = vec![0f32; parts[4].all.end];
            for (part, hz) in parts.iter().skip(1).zip(HARMONIC_TONES_HZ) {
                for (n, v) in data[part.all.clone()].iter_mut().enumerate() {
                    *v = (amplitude(HARMONIC_PEAK_DBFS) * sine(hz, n)) as f32;
                }
            }
            let parts = parts.map(|p| p.all).to_vec();
            ("low tones", parts, HARMONIC_PEAK_DBFS, 0., data)
        }
        Family::LowModulation => {
            if (HIGH_HZ + LOW_HZ) * 2 >= rate {
                return None;
            }
            let parts = modulation_parts(rate);
            let (low, high) = (amplitude(LOW_PEAK_DBFS), amplitude(HIGH_PEAK_DBFS));
            let mut data = vec![0f32; parts[2].all.end];
            for (i, part) in parts.iter().enumerate() {
                for (n, v) in data[part.all.clone()].iter_mut().enumerate() {
                    let h = if i == 1 { 0. } else { high * sine(HIGH_HZ, n) };
                    let l = if i == 0 { 0. } else { low * sine(LOW_HZ, n) };
                    *v = (h + l) as f32;
                }
            }
            let peak = data.iter().fold(0f32, |m, v| m.max(v.abs()));
            let parts = parts.map(|p| p.all).to_vec();
            let peak = 20. * f64::from(peak).log10();
            ("low and high", parts, peak, f64::from(LOW_HZ), data)
        }
        Family::LowStep => {
            let parts = step_parts(rate);
            let mut data = vec![0f32; parts[2].end];
            for (i, part) in parts.iter().enumerate() {
                let level = if i == 1 {
                    STEP_HIGH_DBFS
                } else {
                    STEP_LOW_DBFS
                };
                for n in part.clone() {
                    data[n] = (amplitude(level) * sine(LOW_HZ, n)) as f32;
                }
            }
            let parts = parts.to_vec();
            ("low step", parts, STEP_HIGH_DBFS, f64::from(LOW_HZ), data)
        }
        _ => return None,
    };
    Some(LowWave {
        name,
        samples,
        parts,
        peak_dbfs,
        hz,
    })
}
