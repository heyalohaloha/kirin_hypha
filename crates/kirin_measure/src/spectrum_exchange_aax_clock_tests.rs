use super::*;
use crate::spectrum_runtime::SpectrumInputClock;
use std::thread;

fn exchange_until(
    pre: &SpectrumCoordinator,
    post: &SpectrumCoordinator,
    pre_dir: &Path,
    target: &SpectrumTarget,
    stage: &str,
    ready: impl Fn() -> bool,
) {
    let deadline = Instant::now() + Duration::from_secs(30);
    loop {
        // Feeding and analysis can outlast the request lease on a slow runner. These manual
        // ticks must renew POST before PRE reads it, as the live exchange workers do.
        if post.post_tick("post", Some(target.clone()))
            && pre.pre_tick("pre", pre_dir)
            && post.post_tick("post", Some(target.clone()))
            && ready()
        {
            return;
        }
        assert!(
            Instant::now() < deadline,
            "exchange did not complete: {stage}"
        );
        thread::sleep(Duration::from_millis(2));
    }
}

fn feed(runtime: &SpectrumRuntime, from: i64, to: i64, aax: bool) {
    let mut position = from;
    while position < to {
        // A fixture may run on a loaded machine. Wait for the previous actual
        // worker receipt before producing more, never retry a dropped block.
        assert!(
            runtime.wait_for_input_for_test(Duration::from_secs(5)),
            "analysis did not consume admitted input before frame {position}"
        );
        let frames = 256.min((to - position) as usize);
        let samples = (position..position + frames as i64)
            .flat_map(|sample| {
                let value = 0.1 * (sample as f32 * 0.13).sin();
                [value, value]
            })
            .collect::<Vec<_>>();
        let clock = if aax {
            SpectrumInputClock::VerifiedAax {
                start_samples: position,
                proof_revision: 1,
            }
        } else {
            SpectrumInputClock::LegacyPresentation(position)
        };
        assert!(
            runtime.push_block_from_audio_with_clock(&samples, 2, Some(clock)),
            "ingress rejected {position}: aax={aax} enabled={} mode={:?} complete={}",
            runtime.is_enabled(),
            runtime.analysis_mode(),
            runtime.completed_blocks_for_test()
        );
        position += frames as i64;
    }
}

#[test]
fn aax_perceptual_exchange_joins_the_same_clock_and_rejects_both_mixed_directions() {
    for (pre_aax, post_aax) in [(true, true), (true, false), (false, true)] {
        let temp = tempfile::tempdir().unwrap();
        let pre_dir = temp.path().join("pre");
        let pre_json = pre_dir.join("pre.json");
        crate::atomic_file::write_bytes_atomic(&pre_json, b"{}").unwrap();
        let pre_runtime =
            SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
        let post_runtime =
            SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
        let pre = SpectrumCoordinator::new(48_000, Arc::clone(&pre_runtime));
        let post = SpectrumCoordinator::new(48_000, Arc::clone(&post_runtime));
        let clock = super::clock::TestClock::new();
        pre.use_test_clock(&clock);
        post.use_test_clock(&clock);
        let target = SpectrumTarget::from_pre_json("pre".into(), &pre_json).unwrap();
        assert!(post.set_post_analysis_mode(AnalysisViewMode::Perceptual));
        post.set_post_visible(true);
        exchange_until(&pre, &post, &pre_dir, &target, "initial request", || true);
        feed(&pre_runtime, 960_000, 962_048, pre_aax);
        feed(&post_runtime, 960_000, 962_048, post_aax);
        exchange_until(&pre, &post, &pre_dir, &target, "shared epoch", || {
            post_runtime.perceptual_state_epoch().is_some()
                && pre_runtime.perceptual_state_epoch() == post_runtime.perceptual_state_epoch()
        });
        let epoch = post_runtime
            .perceptual_state_epoch()
            .expect("future shared reset");
        assert_eq!(pre_runtime.perceptual_state_epoch(), Some(epoch));
        let end = epoch + 9_600;
        feed(&pre_runtime, 962_048, end, pre_aax);
        feed(&post_runtime, 962_048, end, post_aax);
        let deadline = Instant::now() + Duration::from_secs(30);
        loop {
            let ready = [&pre_runtime, &post_runtime].iter().all(|runtime| {
                runtime.try_perceptual_history().is_some_and(|history| {
                    history
                        .newest()
                        .is_some_and(|frame| frame.presentation_end_samples == end)
                })
            });
            if ready {
                break;
            }
            assert!(
                Instant::now() < deadline,
                "both real workers complete the exact window"
            );
            thread::sleep(Duration::from_millis(2));
        }
        // Exercise a computation pause beyond one lease instead of depending on runner speed.
        clock.advance(Duration::from_millis(REQUEST_LEASE_MS as u64 + 50));
        let expected_status = if pre_aax == post_aax {
            SpectrumViewStatus::Active
        } else {
            SpectrumViewStatus::Unavailable
        };
        exchange_until(
            &pre,
            &post,
            &pre_dir,
            &target,
            "exact window publication",
            || {
                read_perceptual_snapshot(&pre_dir).is_some_and(|snapshot| {
                    snapshot
                        .history
                        .newest()
                        .is_some_and(|frame| frame.presentation_end_samples == end)
                }) && post
                    .try_view()
                    .is_some_and(|view| view.status == expected_status)
            },
        );
        assert_eq!(pre_runtime.perceptual_state_epoch(), Some(epoch));
        assert_eq!(post_runtime.perceptual_state_epoch(), Some(epoch));
        let view = post.try_view().unwrap();
        if pre_aax == post_aax {
            assert_eq!(view.status, SpectrumViewStatus::Active);
            assert!(view.perceptual_difference.is_some());
            assert!(view.perceptual_difference.unwrap().delta_sharpness.abs() < 1.0e-10);
            assert!(post_runtime.push_block_from_audio_with_clock(
                &[0.1; 512],
                2,
                Some(SpectrumInputClock::VerifiedAax {
                    start_samples: end,
                    proof_revision: 2
                })
            ));
            let changed = post.try_view().unwrap();
            assert_eq!(changed.status, SpectrumViewStatus::WarmingUp);
            assert!(changed.perceptual_difference.is_none());
            // Equal endpoint/epoch cannot carry the prior Active lease across a clock cutover.
            feed(&post_runtime, end + 256, end + 512, false);
            assert!(post_runtime.wait_for_input_for_test(Duration::from_secs(5)));
            let request = read_request(&pre_dir).expect("still-current pre request");
            for _ in 0..2 {
                assert!(post.post_tick("post", Some(target.clone())));
                let cut = post.try_view().unwrap();
                assert_eq!(cut.status, SpectrumViewStatus::Unavailable);
                assert!(cut.perceptual_difference.is_none());
                assert_eq!(
                    read_request(&pre_dir)
                        .expect("clock mismatch retains request")
                        .request_id,
                    request.request_id
                );
            }
            assert!(
                post_runtime.take_perceptual_rearm_required(),
                "the clock mismatch must not consume the real missed-aperture witness"
            );
        } else {
            assert_eq!(view.status, SpectrumViewStatus::Unavailable);
            assert!(view.perceptual_difference.is_none());
            assert_eq!(view.perceptual_timeline.frames().len(), 0);
        }
        post.shutdown();
        pre.shutdown();
        post_runtime.shutdown_and_join();
        pre_runtime.shutdown_and_join();
    }
}

fn seed_publication(post: &SpectrumCoordinator, mode: AnalysisViewMode, end: i64) {
    if mode == AnalysisViewMode::Perceptual {
        assert!(post.store_perceptual_view(
            SpectrumViewStatus::Active,
            &[crate::perceptual::PerceptualDifference {
                presentation_end_samples: end,
                sample_rate: 48_000,
                aperture_samples: 4_800,
                state_epoch_samples: 0,
                channel_mode: SpectrumChannelMode::Lr,
                channels: 2,
                pre_sharpness: 1.0,
                post_sharpness: 1.4,
                delta_sharpness: 0.4,
                pre_psb: None,
                post_psb: None,
            }],
            post.runtime.analysis_clock_token(),
        ));
    } else {
        let pre = super::view_tests::frame(end, -30.0);
        let local = super::view_tests::frame(end, -20.0);
        let mut post_history = SpectrumHistory::with_capacity();
        post_history.push(local.clone());
        // This fixture seeds a real-known-fresh observation at the publication seam.
        // Production FULL rejects un-timestamped history.
        post_history.stamp_local_publication(Some(post.clock_now()));
        post.store_stamped_spectrum_sequence(
            &[crate::difference_post_minus_pre(&local, &pre).unwrap()],
            Some(&post_history),
            false,
            post.runtime.analysis_clock_token(),
        );
    }
}

/// Drive real runtime clock admission, but seed the already matched display at the
/// publication seam. There is deliberately no POST tick after either cut.
#[test]
fn clock_cut_retires_stored_sharp_and_freq_even_before_the_next_post_tick() {
    for mode in [AnalysisViewMode::Perceptual, AnalysisViewMode::Spectrum] {
        for change in 0..3 {
            let legacy = SpectrumInputClock::LegacyPresentation;
            let verified = |start_samples, proof_revision| {
                if mode == AnalysisViewMode::Perceptual {
                    SpectrumInputClock::VerifiedAax {
                        start_samples,
                        proof_revision,
                    }
                } else {
                    // AAX VerifiedAax is not an admitted FREQ clock; FREQ uses VST3 here.
                    SpectrumInputClock::VerifiedVst3 {
                        start_samples,
                        proof_revision,
                    }
                }
            };
            let (first, next, final_clock) = match change {
                0 => (verified(4_544, 1), verified(4_800, 2), legacy(5_056)),
                1 => (legacy(4_544), verified(4_800, 1), verified(5_056, 1)),
                _ => (verified(4_544, 1), verified(4_800, 2), verified(5_056, 2)),
            };
            let runtime =
                SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
            assert!(runtime.set_analysis_mode(mode));
            // This publication-seam test has no POST tick to start the ordinary runtime.
            assert!(runtime.set_enabled(true));
            let post = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
            assert!(runtime.push_block_from_audio_with_clock(&[0.1; 512], 2, Some(first)));
            assert!(runtime.wait_for_input_for_test(Duration::from_secs(5)));
            seed_publication(&post, mode, 4_800);
            let active = post.try_view().unwrap();
            assert_eq!(
                active.status,
                SpectrumViewStatus::Active,
                "{mode:?}/{change}"
            );
            assert!(active.difference.is_some() || active.perceptual_difference.is_some());
            if mode == AnalysisViewMode::Spectrum {
                assert!(active.post_spectrum.is_some());
                assert_eq!(active.post_spectrum_history.frames().count(), 1);
            }
            let cut = post
                .try_view_after_clone(|| {
                    assert!(runtime.push_block_from_audio_with_clock(&[0.1; 512], 2, Some(next)));
                })
                .unwrap();
            assert_eq!(
                cut.status,
                SpectrumViewStatus::WarmingUp,
                "{mode:?}/{change}"
            );
            assert!(cut.difference.is_none() && cut.perceptual_difference.is_none());
            assert!(cut.post_spectrum.is_none());
            assert_eq!(cut.post_spectrum_history.frames().count(), 0);
            assert_eq!(
                post.view.lock().unwrap().status,
                SpectrumViewStatus::WarmingUp
            );
            assert!(runtime.wait_for_input_for_test(Duration::from_secs(5)));
            assert!(runtime.push_block_from_audio_with_clock(&[0.1; 512], 2, Some(final_clock)));
            assert!(runtime.wait_for_input_for_test(Duration::from_secs(5)));
            let still_cut = post.try_view().unwrap();
            assert_eq!(
                still_cut.status,
                SpectrumViewStatus::WarmingUp,
                "{mode:?}/{change}"
            );
            assert!(still_cut.difference.is_none() && still_cut.perceptual_difference.is_none());
            assert!(still_cut.post_spectrum.is_none());
            assert_eq!(still_cut.post_spectrum_history.frames().count(), 0);
            assert_eq!(still_cut.perceptual_timeline.frames().len(), 0);
            assert_eq!(still_cut.spectrum_timeline.frames().count(), 0);
            seed_publication(&post, mode, 5_312);
            let fresh = post.try_view().unwrap();
            assert_eq!(fresh.status, SpectrumViewStatus::Active);
            if mode == AnalysisViewMode::Spectrum {
                assert_eq!(fresh.post_spectrum.unwrap().presentation_end_samples, 5_312);
                assert_eq!(fresh.post_spectrum_history.frames().count(), 1);
            }
            post.shutdown();
            runtime.shutdown_and_join();
        }
    }
}

#[test]
fn in_flight_read_cannot_publish_after_post_definition_changes() {
    fn fill_complete_unpublished_pair(
        pre: &SpectrumCoordinator,
        post: &SpectrumCoordinator,
        target: &SpectrumTarget,
        mode: AnalysisViewMode,
        start: i64,
    ) -> (PostSession, i64) {
        let dir = &target.instance_dir;
        exchange_until(pre, post, dir, target, "fresh request only", || true);
        let mut end = start + 12_800;
        let pre_rt = &pre.runtime;
        let post_rt = &post.runtime;
        if mode == AnalysisViewMode::Perceptual {
            feed(pre_rt, start, start + 2_048, false);
            feed(post_rt, start, start + 2_048, false);
            exchange_until(pre, post, dir, target, "fresh SHARP epoch only", || {
                let epoch = post_rt.perceptual_state_epoch();
                epoch.is_some() && epoch == pre_rt.perceptual_state_epoch()
            });
            let epoch = post_rt.perceptual_state_epoch().unwrap();
            end = epoch + 9_600;
            feed(pre_rt, start + 2_048, end, false);
            feed(post_rt, start + 2_048, end, false);
        } else {
            feed(pre_rt, start, end, false);
            feed(post_rt, start, end, false);
        }
        for runtime in [pre_rt, post_rt] {
            assert!(runtime.wait_for_input_for_test(Duration::from_secs(5)));
            if mode == AnalysisViewMode::Perceptual {
                assert!(runtime.try_perceptual_history().unwrap().newest().is_some());
            } else {
                assert!(runtime.try_history().unwrap().newest().is_some());
            }
        }
        assert!(pre.pre_tick("pre", dir));
        let session = post.post_session.lock().unwrap().as_ref().unwrap().clone();
        if mode == AnalysisViewMode::Perceptual {
            let remote = read_perceptual_snapshot(dir).unwrap();
            assert_eq!(remote.request_id, session.request_id);
            assert!(remote.history.newest().is_some());
        } else {
            let remote = read_snapshot(dir).unwrap();
            assert_eq!(remote.request_id, session.request_id);
            assert!(remote.history.newest().is_some());
        }
        (session, end)
    }

    for initial in [AnalysisViewMode::Spectrum, AnalysisViewMode::Perceptual] {
        for change in 0..5 {
            let temp = tempfile::tempdir().unwrap();
            let pre_json = temp.path().join("pre").join("pre.json");
            crate::atomic_file::write_bytes_atomic(&pre_json, b"{}").unwrap();
            let target = SpectrumTarget::from_pre_json("pre".into(), &pre_json).unwrap();
            let layout = crate::channel_layout::ChannelLayout::stereo();
            let pre = SpectrumCoordinator::new(48_000, SpectrumRuntime::new(48_000, layout));
            let post = SpectrumCoordinator::new(48_000, SpectrumRuntime::new(48_000, layout));
            let clock = super::clock::TestClock::new();
            pre.use_test_clock(&clock);
            post.use_test_clock(&clock);
            assert!(post.set_post_analysis_mode(initial));
            post.set_post_visible(true);
            let (stale, old_end) =
                fill_complete_unpublished_pair(&pre, &post, &target, initial, 960_000);
            let next_mode = match (change, initial) {
                (2, AnalysisViewMode::Perceptual) => AnalysisViewMode::Spectrum,
                (2, _) => AnalysisViewMode::Perceptual,
                _ => initial,
            };
            assert!(
                !post.join_post_view_after_read(&stale, &target, post.clock_now(), || {
                    match change {
                        0 => assert!(post.set_post_channel_mode(SpectrumChannelMode::Mid)),
                        1 => post.set_pair_authority_revision(stale.authority_revision + 1),
                        2 => assert!(post.set_post_analysis_mode(next_mode)),
                        3 => {
                            assert!(post.set_post_channel_mode(SpectrumChannelMode::Mid));
                            assert!(post.set_post_channel_mode(SpectrumChannelMode::Lr));
                        }
                        _ => {
                            let intermediate = if initial == AnalysisViewMode::Perceptual {
                                AnalysisViewMode::Spectrum
                            } else {
                                AnalysisViewMode::Perceptual
                            };
                            assert!(post.set_post_analysis_mode(intermediate));
                            assert!(post.set_post_analysis_mode(initial));
                        }
                    }
                    if change >= 3 {
                        let slot = post.post_session.lock().unwrap();
                        let current = slot
                            .as_ref()
                            .expect("new request prepared before the next tick");
                        assert_ne!(current.request_id, stale.request_id, "{initial:?}/{change}");
                        assert_eq!(current.state_epoch_samples, None);
                        assert_eq!(post.runtime.perceptual_state_epoch(), None);
                    }
                })
            );
            let rejected = post.try_view().unwrap();
            assert!(rejected.difference.is_none() && rejected.perceptual_difference.is_none());
            assert_ne!(rejected.status, SpectrumViewStatus::Active);

            // A new ordinary request must still be able to produce its own comparison.
            let next_start = if change >= 3 {
                old_end
            } else {
                old_end + 48_000
            };
            let (fresh, _) =
                fill_complete_unpublished_pair(&pre, &post, &target, next_mode, next_start);
            assert_ne!(fresh.request_id, stale.request_id);
            assert!(post.join_post_view_after_read(&fresh, &target, post.clock_now(), || {}));
            let view = post.try_view().unwrap();
            assert_eq!(
                view.status,
                SpectrumViewStatus::Active,
                "{initial:?}/{change}"
            );
            assert_eq!(view.analysis_mode, next_mode);
            let reported_end = match next_mode {
                AnalysisViewMode::Perceptual => {
                    view.perceptual_difference.unwrap().presentation_end_samples
                }
                _ => view.difference.unwrap().presentation_end_samples,
            };
            assert!(reported_end > old_end);
            pre.shutdown();
            post.shutdown();
            pre.runtime.shutdown_and_join();
            post.runtime.shutdown_and_join();
        }
    }
}

#[test]
fn pair_cut_retires_previously_published_comparisons_before_the_next_post_tick() {
    for mode in [AnalysisViewMode::Spectrum, AnalysisViewMode::Perceptual] {
        for cut_after_clone in [false, true] {
            let runtime =
                SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
            assert!(runtime.set_analysis_mode(mode));
            assert!(runtime.set_enabled(true));
            let post = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
            post.set_pair_authority_revision(4);
            assert!(runtime.push_block_from_audio_with_clock(
                &[0.1; 512],
                2,
                Some(SpectrumInputClock::LegacyPresentation(4_544))
            ));
            assert!(runtime.wait_for_input_for_test(Duration::from_secs(5)));
            let clock = runtime.analysis_clock_token();
            seed_publication(&post, mode, 4_800);
            let initial = post.try_view().unwrap();
            assert_eq!(initial.status, SpectrumViewStatus::Active);
            assert!(initial.difference.is_some() || initial.perceptual_difference.is_some());
            let view = if cut_after_clone {
                post.try_view_after_clone(|| post.set_pair_authority_revision(5))
                    .unwrap()
            } else {
                post.set_pair_authority_revision(5);
                post.try_view().unwrap()
            };
            assert_eq!(
                runtime.analysis_clock_token(),
                clock,
                "only the pairing changed"
            );
            assert_eq!(view.status, SpectrumViewStatus::WarmingUp);
            assert!(view.difference.is_none() && view.perceptual_difference.is_none());
            assert_eq!(view.spectrum_timeline.frames().count(), 0);
            assert_eq!(view.perceptual_timeline.frames().len(), 0);
            seed_publication(&post, mode, 5_056);
            assert_eq!(post.try_view().unwrap().status, SpectrumViewStatus::Active);
            post.shutdown();
            runtime.shutdown_and_join();
        }
    }
}
