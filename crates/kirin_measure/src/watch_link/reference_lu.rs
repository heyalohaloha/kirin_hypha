//! Optional local Watch rendering of the selected Reference loudness observation.
use serde::Serialize;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum ReferenceLuWindow {
    Momentary,
    ShortTerm,
    Integrated,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum ReferenceLuZero {
    Ready,
    NoValue,
    NoSong,
}

#[derive(Clone, Debug, PartialEq, Serialize)]
pub struct ReferenceLu {
    window: ReferenceLuWindow,
    zero: ReferenceLuZero,
    delta_lu: Option<f64>,
    zero_lufs: Option<f64>,
    reference_revision: u64,
    reference_label: String,
}

impl ReferenceLu {
    /// Normalize an observation from the local Reference owner; an unknown revision is absent.
    pub fn new(
        window: ReferenceLuWindow,
        zero: ReferenceLuZero,
        delta_lu: f64,
        zero_lufs: f64,
        reference_revision: u64,
        label: &str,
    ) -> Option<Self> {
        // The receiver must be able to compare revisions exactly in a JavaScript integer.
        if !(1..=9_007_199_254_740_991).contains(&reference_revision) {
            return None;
        }
        // A ready zero names a real loudness reference, independently of
        // whether the optional live delta is available. Keep the selected
        // revision/label on an absent zero, but never publish it as ready.
        let zero = if zero == ReferenceLuZero::Ready && !zero_lufs.is_finite() {
            ReferenceLuZero::NoValue
        } else {
            zero
        };
        let finite =
            |value: f64| (zero == ReferenceLuZero::Ready && value.is_finite()).then_some(value);
        Some(Self {
            window,
            zero,
            delta_lu: finite(delta_lu),
            zero_lufs: finite(zero_lufs),
            reference_revision,
            reference_label: if zero == ReferenceLuZero::NoSong {
                String::new()
            } else {
                label
                    .trim()
                    .chars()
                    .filter(|c| !c.is_control())
                    .take(80)
                    .collect()
            },
        })
    }

    pub(super) fn label(&self) -> &str {
        &self.reference_label
    }

    pub(super) fn revision(&self) -> u64 {
        self.reference_revision
    }

    pub(super) fn same_source(&self, other: &Self) -> bool {
        self.window == other.window
            && self.zero == other.zero
            && self.reference_revision == other.reference_revision
            && self.reference_label == other.reference_label
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn reference_lu_v1_states_revision_and_finiteness() {
        let build = |window, zero, delta, reference, revision, label| {
            serde_json::to_value(ReferenceLu::new(
                window, zero, delta, reference, revision, label,
            ))
            .unwrap()
        };
        let ready = build(
            ReferenceLuWindow::ShortTerm,
            ReferenceLuZero::Ready,
            2.0,
            -16.0,
            3,
            "  比較曲  ",
        );
        assert_eq!(
            ready,
            json!({
                "window":"short_term","zero":"ready","delta_lu":2.0,"zero_lufs":-16.0,
                "reference_revision":3,"reference_label":"比較曲"
            })
        );
        let no_value = build(
            ReferenceLuWindow::Integrated,
            ReferenceLuZero::NoValue,
            8.0,
            -2.0,
            4,
            "別の曲",
        );
        assert_eq!(no_value["reference_revision"], 4);
        assert_eq!(no_value["window"], "integrated");
        assert_eq!(no_value["zero"], "no_value");
        assert!(no_value["delta_lu"].is_null() && no_value["zero_lufs"].is_null());
        let no_song = build(
            ReferenceLuWindow::Momentary,
            ReferenceLuZero::NoSong,
            8.0,
            -2.0,
            5,
            "stale",
        );
        assert_eq!(no_song["zero"], "no_song");
        assert_eq!(no_song["reference_label"], "");
        assert!(no_song["delta_lu"].is_null() && no_song["zero_lufs"].is_null());
        let long = "あ".repeat(100);
        let nonfinite = build(
            ReferenceLuWindow::Momentary,
            ReferenceLuZero::Ready,
            f64::NAN,
            f64::INFINITY,
            6,
            &long,
        );
        assert!(nonfinite["delta_lu"].is_null() && nonfinite["zero_lufs"].is_null());
        assert_eq!(
            nonfinite["reference_label"]
                .as_str()
                .unwrap()
                .chars()
                .count(),
            80
        );
        assert!(build(
            ReferenceLuWindow::Momentary,
            ReferenceLuZero::Ready,
            0.0,
            0.0,
            0,
            ""
        )
        .is_null());
    }
    #[test]
    fn reference_lu_mix_sample_is_additive_and_retires_old_selection() {
        use super::super::mix_display::Cache;
        use crate::channel_layout::ChannelLayout;
        use crate::meter_session::{
            MeterSession, MeterSessionPublication, MeterSessionState, WatchRead,
        };
        use serde::Deserialize;
        use std::time::{Duration, Instant};

        // The old reader needs only version + LEVEL and ignores unknown additive fields.
        #[derive(Deserialize, PartialEq, Debug)]
        struct LegacyMix {
            version: u8,
            level: serde_json::Value,
        }

        let mut sample = MeterSession::new(48_000, ChannelLayout::stereo())
            .unwrap()
            .snapshot();
        sample.state = MeterSessionState::Active;
        sample.active_frames = 14_400;
        sample.observed_frames = 14_400;
        sample.current.computed = true;
        // The 2MIX projection requires a finite, current stereo observation.
        sample.stereo.vu_dbfs[0] = Some(-18.0);
        sample.stereo.vu_dbfs[1] = Some(-18.0);
        let publisher = MeterSessionPublication::new(sample.clone());
        publisher.publish_meter_feed(sample, true);
        let WatchRead::Known(observation) = publisher.try_watch_observation() else {
            panic!("synthetic measurement missing");
        };

        let stamp = Instant::now();
        let mut cache = Cache::default();
        let without = cache
            .read(&publisher, observation, 10, stamp)
            .unwrap()
            .render(1)
            .unwrap();
        let without_json: serde_json::Value = serde_json::from_str(&without).unwrap();
        assert!(without_json.get("reference_lu").is_none());
        let first = ReferenceLu::new(
            ReferenceLuWindow::Momentary,
            ReferenceLuZero::Ready,
            1.0,
            -16.0,
            7,
            "First",
        )
        .unwrap();
        cache.select_reference_lu(Some(&first)).unwrap();
        let with = cache
            .read(
                &publisher,
                observation,
                20,
                stamp + Duration::from_millis(200),
            )
            .unwrap()
            .render(2)
            .unwrap();
        let with_json: serde_json::Value = serde_json::from_str(&with).unwrap();
        assert_eq!(with_json["reference_lu"]["reference_revision"], 7);
        assert_eq!(
            serde_json::from_str::<LegacyMix>(&without).unwrap(),
            serde_json::from_str::<LegacyMix>(&with).unwrap()
        );

        let second = ReferenceLu::new(
            ReferenceLuWindow::Momentary,
            ReferenceLuZero::NoValue,
            0.0,
            0.0,
            8,
            "Second",
        )
        .unwrap();
        cache.select_reference_lu(Some(&second)).unwrap();
        let cleared = cache
            .read(
                &publisher,
                observation,
                30,
                stamp + Duration::from_millis(201),
            )
            .unwrap()
            .render(3)
            .unwrap();
        assert!(serde_json::from_str::<serde_json::Value>(&cleared)
            .unwrap()
            .get("reference_lu")
            .is_none());
        let next = cache
            .read(
                &publisher,
                observation,
                40,
                stamp + Duration::from_millis(400),
            )
            .unwrap()
            .render(4)
            .unwrap();
        let next: serde_json::Value = serde_json::from_str(&next).unwrap();
        assert_eq!(next["reference_lu"]["reference_revision"], 8);
        assert_eq!(next["reference_lu"]["reference_label"], "Second");
        assert!(next["reference_lu"]["delta_lu"].is_null());

        cache.select_reference_lu(None).unwrap();
        let redacted = cache
            .read(
                &publisher,
                observation,
                41,
                stamp + Duration::from_millis(401),
            )
            .unwrap()
            .render(5)
            .unwrap();
        assert!(serde_json::from_str::<serde_json::Value>(&redacted)
            .unwrap()
            .get("reference_lu")
            .is_none());
    }
}
