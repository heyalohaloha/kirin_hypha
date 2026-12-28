//! Internal shell-to-measure staging shape. No API exports or Watch fields.
use crate::playback_run_host::HostBlock;

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct NativeHostObservation {
    pub project_frame: i64,
    pub frames: u32,
    pub sample_rate: u32,
    pub transport: u32,
    pub position_valid: u32,
    pub offline: u32,
}

impl NativeHostObservation {
    pub fn into_host_block(self) -> Option<HostBlock> {
        let playing = match self.transport {
            0 => None,
            1 => Some(false),
            2 => Some(true),
            _ => return None,
        };
        if self.sample_rate == 0 || self.position_valid > 1 || self.offline > 1 {
            return None;
        }
        Some(HostBlock {
            playing,
            position: (self.position_valid == 1 && playing.is_some()).then_some(self.project_frame),
            frames: usize::try_from(self.frames).ok()?,
            sample_rate: self.sample_rate,
            offline: self.offline == 1,
            // JUCE PPQ loop positions alone cannot prove an exact sample edge.
            loop_points: None,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn staged_position_requires_known_transport_and_explicit_validity() {
        let known = NativeHostObservation {
            project_frame: -12,
            frames: 64,
            sample_rate: 44_100,
            transport: 2,
            position_valid: 1,
            offline: 0,
        };
        let playing = known.into_host_block().unwrap();
        assert_eq!((playing.playing, playing.position), (Some(true), Some(-12)));
        let unknown = NativeHostObservation {
            transport: 0,
            ..known
        }
        .into_host_block()
        .unwrap();
        assert_eq!((unknown.playing, unknown.position), (None, None));
        let stopped = NativeHostObservation {
            transport: 1,
            position_valid: 0,
            ..known
        }
        .into_host_block()
        .unwrap();
        assert_eq!((stopped.playing, stopped.position), (Some(false), None));
        assert!(NativeHostObservation {
            transport: 9,
            ..known
        }
        .into_host_block()
        .is_none());
    }
}
