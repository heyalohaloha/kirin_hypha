//! POST control thread only. Keep the resolved body and the actual capture
//! receipts together. The route qualification ticket describes a safety sweep.
use super::super::super::{measure_pair_storage_project, read};
use super::{read_result, Descriptor, KirinSignalTrialOwner, Reading, Repeatability, Schedule};
use crate::measure_display_ffi::{
    kirin_hypha_measure_display_owner_service, KirinMeasureDisplayOwner,
};
use kirin_measure::{
    measure_completed_document::{CompletedLocalMeasurement, CompletedRepeat},
    measure_export::{Basis, Metric, Plan, PlotEvidence, SignalKind, Source, SyncPrefix, Wrapper},
    measure_presentation::MeasureState,
    measure_probe_signal::SYNC_FRAMES,
    measure_result_owner::{adapter::RunState, MeasureRunContext},
};
use std::{
    ffi::{c_char, c_void, CStr},
    num::NonZeroU32,
    panic::{catch_unwind, AssertUnwindSafe},
    ptr,
    time::{SystemTime, UNIX_EPOCH},
};

#[path = "measure_product_signal_replay_file.rs"]
mod replay;

struct Packet {
    key: [u64; 4],
    document: CompletedLocalMeasurement,
}

fn measured(id: &str, unit: &str, value: f64) -> Metric {
    Metric {
        id: id.into(),
        unit: unit.into(),
        value: Some(value),
        basis: Basis::Raw,
        spread: None,
        state: MeasureState::Measured,
        evidence: None,
        curve: vec![],
    }
}

fn repeated(id: &str, reading: Repeatability) -> Metric {
    let mut row = measured(id, "dB", 0.);
    row.value = None;
    row.state = match reading {
        Repeatability::Measured { db, spread_db } => {
            row.value = Some(db);
            row.spread = Some(spread_db);
            MeasureState::Measured
        }
        Repeatability::Varying { min_db, max_db } => {
            row.spread = Some(max_db - min_db);
            row.evidence = Some(PlotEvidence::Varying {
                min: min_db,
                max: max_db,
            });
            MeasureState::Varying
        }
        Repeatability::BelowFloor => MeasureState::BelowFloor,
        Repeatability::OutOfRange => MeasureState::OutOfRange,
        Repeatability::NotMeasured => MeasureState::NotMeasured,
    };
    row
}

fn body(d: Descriptor) -> Option<Plan> {
    let signal = match (d.purpose, d.wave, d.repeats) {
        (1, 1, 3) | (2, 1, 1) => SignalKind::Sine,
        (2, 2, 1) if d.hz == 0. => SignalKind::Pink,
        _ => return None,
    };
    Some(Plan {
        id: format!("signal-{}", d.id),
        signal: Some(signal),
        seed: Some(d.seed),
        levels_dbfs: vec![d.peak],
        frequencies_hz: if d.wave == 1 { vec![d.hz] } else { vec![] },
        step_frames: vec![],
        sync_prefix: Some(SyncPrefix {
            frames: SYNC_FRAMES,
            peak_dbfs: -60.,
        }),
        duration_samples: u64::from(d.frames),
        repeats: d.repeats.try_into().ok()?,
        delay_samples: None,
        calibration_id: None,
    })
}

fn packet(owner: &KirinSignalTrialOwner) -> Option<Packet> {
    // Apply the display's own ticket, route, final take and finite-value checks.
    let point = read_result(owner)?;
    let p = owner.product.as_ref()?;
    let pair = &p.spec.pair;
    let host = &pair.post.host;
    let (d, digest) = p.phase.signal_export?;
    let Schedule::Finished(m) = &p.phase.schedule else {
        return None;
    };
    if p.automatic != 0 || point.plan != d.id || point.count != d.repeats {
        return None;
    }
    let (plan, condition, mut results) = match (d.purpose, &m.reading) {
        (2, Reading::Level { .. }) => (
            body(d)?,
            "LEVEL",
            vec![
                measured("pre_lufs_m", "LUFS", point.low),
                measured("post_lufs_m", "LUFS", point.high),
                measured("delta_lu", "LU", point.value),
            ],
        ),
        (1, Reading::Grid(g)) => (
            body(d)?,
            "LEVEL x FREQ",
            vec![
                measured("pre_peak_dbfs", "dBFS", g.measured_pre_peak_dbfs),
                repeated("gain", g.gain),
                repeated("thd", g.thd),
            ],
        ),
        (1 | 2, _) => return None,
        _ => replay::document(&d, &point, m, host.rate)?,
    };
    // Standalone LEVEL x FREQ has a direct save path, not replay's AUTO rows.
    // The original floor keeps no value; its proven negative bound is separate.
    if let (1, Reading::Grid(g)) = (d.purpose, &m.reading) {
        if matches!(g.thd, Repeatability::BelowFloor) {
            if let Some(bound) = g.thd_limit_db.filter(|x| x.is_finite() && *x < 0.) {
                results.push(measured("thd_at_most", "dB", bound));
            }
        }
    }
    let mut observed_repeats = Vec::new();
    for (i, t) in m.receipts.iter().enumerate() {
        if t.digest != digest
            || t.body_first.checked_sub(t.first.position)? != i64::from(SYNC_FRAMES)
            || t.body_frames.get() != plan.duration_samples
            || t.end.checked_sub(t.body_first)? != i64::from(d.frames)
        {
            return None;
        }
        observed_repeats.push(CompletedRepeat {
            capture_id: t.id,
            frames: t.end.checked_sub(t.first.position)?.try_into().ok()?,
        });
        results.push(measured(
            &format!("delay_{}", i + 1),
            "samples",
            t.lag_samples,
        ));
    }
    let context = MeasureRunContext {
        project_hash: measure_pair_storage_project(pair)?.to_owned(),
        pre_instance_id: read(&pair.pre.instance)?.into(),
        post_instance_id: read(&pair.post.instance)?.into(),
        wrapper: match host.wrapper {
            1 => Wrapper::Au,
            2 => Wrapper::Vst3,
            3 => Wrapper::Aax,
            _ => return None,
        },
        sample_rate_hz: host.rate,
        buffer_frames: host.buffer,
        source: Source::Signal,
        plan,
    };
    let daw = read(&host.executable)?;
    Some(Packet {
        key: [point.run, point.plan, point.generation, point.receipt],
        document: CompletedLocalMeasurement {
            observed_context: context,
            observed_points: 1,
            observed_repeats,
            measured_at_unix_ms: SystemTime::now()
                .duration_since(UNIX_EPOCH)
                .ok()?
                .as_millis()
                .try_into()
                .ok()?,
            hypha_version: String::new(),
            os: std::env::consts::OS.into(),
            daw: if daw.eq_ignore_ascii_case("reaper64") || daw.eq_ignore_ascii_case("reaper") {
                "REAPER"
            } else {
                daw
            }
            .into(),
            pair_name: String::new(),
            condition_name: condition.into(),
            results,
        },
    })
}

// The registry holds ownerService until the independent copy is complete.
#[no_mangle]
unsafe extern "C" fn kirin_hypha_signal_file_copy(
    owner: *const KirinSignalTrialOwner,
) -> *mut c_void {
    catch_unwind(AssertUnwindSafe(|| {
        unsafe { owner.as_ref() }
            .and_then(packet)
            .map_or(ptr::null_mut(), |p| Box::into_raw(Box::new(p)).cast())
    }))
    .unwrap_or(std::ptr::null_mut())
}

#[no_mangle]
unsafe extern "C" fn kirin_hypha_signal_file_free(raw: *mut c_void) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !raw.is_null() {
            drop(unsafe { Box::from_raw(raw.cast::<Packet>()) });
        }
    }));
}

// Consumes the unique registry copy even if the selection is already stale.
// No filesystem work. The existing file chooser still requires explicit consent.
#[no_mangle]
unsafe extern "C" fn kirin_hypha_signal_file_accept(
    owner: *mut KirinMeasureDisplayOwner,
    raw: *mut c_void,
    run: u64,
    plan: u64,
    generation: u64,
    receipt: u64,
    version: *const c_char,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        let accepted = (|| {
            if raw.is_null() {
                return None;
            }
            let packet = unsafe { Box::from_raw(raw.cast::<Packet>()) };
            if packet.key != [run, plan, generation, receipt] || version.is_null() {
                return None;
            }
            let owner = unsafe { owner.as_mut() }?;
            let mut doc = packet.document;
            doc.hypha_version = unsafe { CStr::from_ptr(version) }.to_str().ok()?.to_owned();
            let endpoint =
                owner.begin_local_result(doc.observed_context.clone(), NonZeroU32::MIN)?;
            let completed = endpoint.complete(doc);
            unsafe { kirin_hypha_measure_display_owner_service(owner) };
            completed.ok()?;
            matches!(owner.display_state(), RunState::Ready(_)).then_some(())
        })();
        u8::from(accepted.is_some())
    }))
    .unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::measure_display_ffi::{
        kirin_hypha_measure_display_owner_create, kirin_hypha_measure_display_owner_destroy,
    };
    use std::num::NonZeroU64;

    fn plan(purpose: u32, wave: u32) -> Descriptor {
        Descriptor {
            id: 71,
            seed: 102,
            hz: if wave == 1 { 1000. } else { 0. },
            peak: -18.,
            frames: 48000,
            repeats: if purpose == 1 { 3 } else { 1 },
            wave,
            purpose,
            digest: [0; 32],
        }
    }

    #[test]
    fn standalone_plans_do_not_inherit_the_safety_sweep() {
        let pink = body(plan(2, 2)).unwrap();
        assert_eq!(pink.signal, Some(SignalKind::Pink));
        assert_eq!(pink.seed, Some(102));
        assert!(pink.frequencies_hz.is_empty());
        assert_eq!(
            pink.recorded_capture_frames(),
            Some(48000 + u64::from(SYNC_FRAMES))
        );
        assert_eq!(body(plan(2, 1)).unwrap().frequencies_hz, vec![1000.]);
        assert!(body(plan(1, 2)).is_none());
        assert!(body(plan(23, 1)).is_none());
        let floor = repeated("thd", Repeatability::BelowFloor);
        assert_eq!(floor.state, MeasureState::BelowFloor);
        assert!(floor.value.is_none());
    }

    fn fixture(ids: &[u64]) -> Box<Packet> {
        let results = vec![repeated(
            "gain",
            Repeatability::Varying {
                min_db: -2.,
                max_db: 1.,
            },
        )];
        assert_eq!(results[0].spread, Some(3.));
        assert!(results[0].value.is_none() && results[0].curve.is_empty());
        let observed_context = MeasureRunContext {
            project_hash: "project".into(),
            pre_instance_id: "pre".into(),
            post_instance_id: "post".into(),
            wrapper: Wrapper::Vst3,
            sample_rate_hz: 48000,
            buffer_frames: 512,
            source: Source::Signal,
            plan: body(plan(1, 1)).unwrap(),
        };
        let observed_repeats = ids
            .iter()
            .map(|&id| CompletedRepeat {
                capture_id: NonZeroU64::new(id).unwrap(),
                frames: 48000 + u64::from(SYNC_FRAMES),
            })
            .collect();
        Box::new(Packet {
            key: [5, 71, 6, 9],
            document: CompletedLocalMeasurement {
                observed_context,
                observed_points: 1,
                observed_repeats,
                measured_at_unix_ms: 1000,
                hypha_version: String::new(),
                os: "windows".into(),
                daw: "REAPER".into(),
                pair_name: String::new(),
                condition_name: "LEVEL x FREQ".into(),
                results,
            },
        })
    }

    #[test]
    fn signal_json_keeps_the_body_span_and_varying_evidence() {
        use kirin_measure::measure_completed_document::completed_local_document;
        use kirin_measure::measure_export::{read_local_json, write_local_json};
        let mut observed = fixture(&[7, 8, 9]).document;
        observed.hypha_version = "1.1.60".into();
        let document =
            completed_local_document(observed.observed_context.clone(), NonZeroU32::MIN, observed)
                .unwrap();
        let mut bytes = Vec::new();
        write_local_json(&mut bytes, &document).unwrap();
        let decoded = read_local_json(bytes.as_slice()).unwrap();
        assert_eq!(decoded.plan.duration_samples, 48000);
        assert_eq!(decoded.plan.repeats, 3);
        assert_eq!(decoded.plan.sync_prefix.unwrap().frames, SYNC_FRAMES);
        assert_eq!(decoded.results[0].state, MeasureState::Varying);
        assert_eq!(decoded.results[0].evidence, document.results[0].evidence);
    }

    #[test]
    fn only_the_same_finished_trial_reaches_the_display_owner() {
        for (ids, generation, expected) in [
            (&[7, 8, 9][..], 6, 1),
            (&[7, 8, 9][..], 5, 0),
            (&[7, 9][..], 6, 0),
            (&[7, 7, 9][..], 6, 0),
        ] {
            let owner = kirin_hypha_measure_display_owner_create();
            assert!(!owner.is_null());
            unsafe {
                let result = kirin_hypha_signal_file_accept(
                    owner,
                    Box::into_raw(fixture(ids)).cast(),
                    5,
                    71,
                    generation,
                    9,
                    c"1.1.60".as_ptr(),
                );
                let ready = matches!((*owner).display_state(), RunState::Ready(_));
                kirin_hypha_measure_display_owner_destroy(owner);
                assert_eq!(result, expected);
                assert_eq!(ready, expected == 1);
            }
        }
    }

    /// The standalone v1 row of a gain with no number carries no cause: the
    /// same bytes whether the take was short or not.
    #[test]
    fn a_gain_with_no_number_keeps_the_v1_bytes() {
        assert_eq!(
            serde_json::to_string(&repeated("gain", Repeatability::NotMeasured)).unwrap(),
            r#"{"id":"gain","unit":"dB","value":null,"basis":{"kind":"raw"},"spread":null,"state":"not_measured","curve":[]}"#
        );
    }
}
