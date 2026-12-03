use super::*;
use crate::{
    analysis_lease::analysis_slot_paths,
    channel_layout::ChannelLayout,
    meter_session::{MeterSession, MeterSessionPublication},
    watch_link::{Cause, LocalWatchDisplay, Measurement, WatchMetadata, WatchView},
};
use serde_json::Value;

#[test]
fn eight_admitted_track_freq_watch_rows_are_spectrum_only() {
    let temp = tempfile::tempdir().unwrap();
    let paths = analysis_slot_paths(temp.path(), "analysis");
    let layout = ChannelLayout::stereo();
    let mut meter = MeterSession::new(48_000, layout).unwrap();
    let publication = Arc::new(MeterSessionPublication::new(meter.snapshot()));
    let pcm: Vec<f64> = (0..14_400)
        .flat_map(|index| {
            let phase = std::f64::consts::TAU * f64::from(index) / 48.0;
            [phase.sin() * 0.2, phase.cos() * 0.2]
        })
        .collect();
    assert!(meter.push_active(&pcm));
    publication.publish_meter_feed(meter.snapshot(), true);

    let posts: [_; crate::ANALYSIS_SLOT_COUNT + 1] = std::array::from_fn(|_| {
        let post = SpectrumCoordinator::new_with_lease(
            48_000,
            SpectrumRuntime::new(48_000, layout),
            AnalysisLease::at_paths(paths.clone()),
        );
        post.set_post_visible(true);
        post
    });
    for (index, post) in posts.iter().enumerate() {
        let name = format!("Track {}", index + 1);
        let allowed = post.post_tick_for_owner(&name, None, &name);
        assert_eq!(allowed, index < 8);
        assert_eq!(post.runtime.is_enabled(), allowed);

        let metadata = Arc::new(WatchMetadata::default());
        metadata.set_measurement(Some(Measurement::Track));
        metadata.set_link_window(
            Some(10),
            None,
            WatchView::from_codes(3, 8, 1, 0),
            Cause::User,
            false,
        );
        if allowed {
            // A synthetic frame in each already-admitted real runtime. The CPU bench separately
            // drives measured audio through the analyzers; this test checks Watch projection.
            post.runtime.seed_watch_spectrum_for_test(Instant::now());
        }
        let display = LocalWatchDisplay::new(Some(Arc::clone(&publication)), metadata, 2)
            .with_spectrum(Arc::clone(&post.runtime));
        let watch_path = temp.path().join(format!("track-{index}.json"));
        let wire: Value = serde_json::from_str(&display.extend_post(
            r#"{"v":2,"role":"POST"}"#.into(),
            crate::SignalState::Active,
            &watch_path,
            &name,
        ))
        .unwrap();
        assert_eq!(wire["context"]["measurement"], "track");
        let facet = &wire["mix_display"];
        assert!(facet.get("level").is_none());
        assert!(facet.get("space").is_none());
        if allowed {
            assert_eq!(facet["spectrum"]["band_count"], 256);
            assert!(facet["spectrum"]["bands"].is_string());
        } else {
            assert!(facet["spectrum"].is_null());
        }
        assert!(facet["seq"].as_u64().unwrap() <= wire["link"]["seq"].as_u64().unwrap());
    }
    for post in posts {
        post.shutdown();
        post.runtime.shutdown_and_join();
    }
}

#[test]
fn visible_post_generation_retires_its_lease_and_waiting_io_admits_next_owner() {
    let temp = tempfile::tempdir().unwrap();
    let paths = analysis_slot_paths(temp.path(), "analysis");
    let layout = ChannelLayout::stereo();
    let posts: [_; crate::ANALYSIS_SLOT_COUNT + 1] = std::array::from_fn(|_| {
        let post = SpectrumCoordinator::new_with_lease(
            48_000,
            SpectrumRuntime::new(48_000, layout),
            AnalysisLease::at_paths(paths.clone()),
        );
        post.set_post_visible(true);
        post
    });
    let waiting = &posts[crate::ANALYSIS_SLOT_COUNT];
    for (index, post) in posts[..crate::ANALYSIS_SLOT_COUNT].iter().enumerate() {
        let name = format!("Track {}", index + 1);
        assert!(post.post_tick_for_owner(&name, None, &name));
    }
    waiting.service_post_endpoint("Waiting", None, "Waiting");
    assert!(!waiting.runtime.is_enabled());
    assert_eq!(waiting.try_view().unwrap().analysis_occupied_slots, 8);

    let closing = &posts[0];
    let prior = closing.visible_post_generation().unwrap();
    closing.set_post_visible(false);
    assert_eq!(
        closing
            .admit_visible_analysis_lease(prior, "Track 1")
            .unwrap(),
        None
    );
    assert!(!closing.runtime.is_enabled());
    assert_eq!(
        closing.try_view().unwrap().status,
        SpectrumViewStatus::Hidden
    );

    // No visibility/selection change on the waiting POST: its ordinary next IO
    // tick gets the returned slot. The previous generation never reacquires it.
    waiting.service_post_endpoint("Waiting", None, "Waiting");
    assert!(waiting.runtime.is_enabled());
    closing.set_post_visible(true);
    assert_ne!(closing.visible_post_generation(), Some(prior));
    assert_eq!(
        closing
            .admit_visible_analysis_lease(prior, "Track 1")
            .unwrap(),
        None
    );
    assert!(!closing.post_tick_for_owner("Track 1", None, "Track 1"));
    assert!(!closing.runtime.is_enabled());
    assert!(waiting.runtime.is_enabled());
    for post in posts {
        post.shutdown();
        post.runtime.shutdown_and_join();
    }
}
