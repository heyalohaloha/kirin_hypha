//! What one AUTO recipe asks of the chain. The names are written to the saved
//! file, so an existing one is never renamed or reordered.
use serde::Serialize;

#[derive(Clone, Copy, Debug, Eq, Ord, PartialEq, PartialOrd, Serialize)]
pub enum Family {
    Safety,
    Sync,
    Sweep,
    Pink,
    AttackRelease,
    Step,
    Burst,
    Harmonics18,
    Harmonics6,
    NoiseFloor,
    Thdn,
    Smpte,
    TwinTone,
    HarmonicSweep,
    Alias,
    Left,
    Right,
    Mid,
    Side,
    Loudness,
    TruePeak,
    TruePeakPair,
    Hardware,
    Cpu,
    /// Orders 2 to 10 of low tones against a quiet floor in the same take.
    LowHarmonics,
    /// A small high tone with and without a low tone under it.
    LowModulation,
    /// A low carrier stepping up and back down.
    LowStep,
}
