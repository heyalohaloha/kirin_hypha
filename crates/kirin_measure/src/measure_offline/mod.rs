//! Offline MEASURE calculations on captured samples. No audio routing or playback.
pub mod aliasing;
pub mod decay;
mod distortion;
pub mod distortion_settlement;
pub mod dynamics;
pub mod fold_repeat;
pub mod gain_judgement;
#[cfg(test)]
mod gain_truth_tests;
pub mod gain_windows;
mod harmonic_ls_operator;
pub mod harmonic_steady;
pub mod harmonic_temporal;
pub mod harmonics;
pub mod history;
mod imd_smpte_motion;
pub mod imd_temporal;
pub mod intermodulation;
pub mod level_frequency;
pub mod settle;
pub mod sideband_temporal;
pub mod stereo;
pub mod time_response;
pub mod waveshaping;

#[cfg(test)]
mod motion_guard_tests;
