//! Immutable, non-RT AUTO v2 export. Capture authority never crosses this boundary.
use super::{Advance, AutoSession, Cell, Id, Observation, PointId, RunContext};
#[path = "measure_auto_file.rs"]
pub mod file;
use crate::measure_presentation::repeats::subtraction_roundoff;
use serde::Serialize;
use std::collections::BTreeMap;

#[derive(Serialize)]
struct Snapshot<'a> {
    schema: &'static str,
    context: &'a RunContext,
    plan: &'a [Cell],
    completed: &'a BTreeMap<u32, Observation>,
    unavailable: &'a BTreeMap<u32, String>,
    stopped: bool,
    #[serde(skip_serializing_if = "Option::is_none")]
    end: Option<&'a file::EndNote>,
}
pub struct Export {
    pub json: Vec<u8>,
    pub csv: String,
    /// UTF-8 PNG iTXt key/value, also the content address of the exact companion JSON.
    pub png_identity: (&'static str, String),
}
pub struct Comparison<'a> {
    pub previous: &'a Observation,
    pub current: &'a Observation,
    pub changed: bool,
}
include!("measure_result_bundle_session.rs");

include!("measure_result_png_metadata.rs");
#[cfg(test)]
mod tests {
    use super::{super::*, file::*};
    use crate::measure_export::{Plan, SignalKind, Source};
    use crate::measure_presentation::MeasureState;
    use crate::measure_probe_signal::program::resolve_cell;
    use crate::measure_result_owner::{MeasureResultOwner, MeasureRunContext};
    use serde_json::Value;

    fn id(x: u64) -> Id {
        Id::new(x).unwrap()
    }
    fn session(run: u64) -> AutoSession {
        let source = MeasureRunContext {
            project_hash: "fixture-project".into(),
            pre_instance_id: "fixture-pre".into(),
            post_instance_id: "fixture-post".into(),
            wrapper: Wrapper::Vst3,
            sample_rate_hz: 48000,
            buffer_frames: 128,
            source: Source::Signal,
            plan: Plan {
                id: "safety-91".into(),
                signal: Some(SignalKind::Sweep),
                seed: None,
                levels_dbfs: vec![-60.],
                frequencies_hz: vec![],
                step_frames: vec![],
                sync_prefix: None,
                duration_samples: 9600,
                repeats: 1,
                delay_samples: None,
                calibration_id: None,
            },
        };
        let ticket = MeasureResultOwner::new()
            .unwrap()
            .begin(source.clone())
            .unwrap();
        begin_auto(
            RunContext {
                ticket,
                run: id(run),
                pair_epoch: id(101),
                project_hash: source.project_hash,
                pre_instance_id: source.pre_instance_id,
                post_instance_id: source.post_instance_id,
                os: "test-os".into(),
                daw_version: "test-version".into(),
                host: "test-host".into(),
                hypha_version: "1.1.60".into(),
                wrapper: source.wrapper,
                sample_rate: source.sample_rate_hz,
                buffer_frames: source.buffer_frames,
                block_frames: None,
                calibration: None,
                delay_samples: 4.,
                resumed_runs: Vec::new(),
            },
            AutoPlan::Full,
        )
        .unwrap()
    }
    // Use real bounded recipe definitions but anonymous numerical observations.
    fn accept(s: &mut AutoSession, first: u64) -> Receipt {
        let run = s.context.run;
        let r = resolve_cell(s.next_cell().unwrap(), 48000, id(91), run.get(), 0.)
            .unwrap()
            .recipe;
        let ticket = s.next_recipe(r.clone()).unwrap();
        let ordinal = ticket.point.ordinal;
        let takes: Vec<_> = (0..r.cell.repeats())
            .map(|j| GridGainTake {
                receipt: id(first + j as u64),
                gain_db: 0.0,
            })
            .collect();
        let evidence = takes
            .iter()
            .map(|t| CaptureProof {
                point: ticket.point,
                receipt: t.receipt,
                plan: r.plan,
                digest: r.program_digest,
                first: 1_000_000 * t.receipt.get() as i64,
                epoch: id(33),
                clock: id(90),
                frames: r.frames,
            })
            .collect();
        let last_take = takes.last().unwrap().receipt.get();
        assert_ne!(
            s.accept(ObservedMetrics {
                ticket,
                owner: s.context.ticket,
                qualified: true,
                takes,
                evidence
            }),
            Advance::Rejected
        );
        Receipt {
            session: run.get(),
            ordinal,
            plan_id: 91,
            pair_epoch: 101,
            stage_run: last_take + 45,
            last_take,
            digest: r.program_digest,
            kind: 10,
            qualifier: 0,
            limited_floor: false,
            lag_samples: vec![4.; 3],
            sweep_alignment_samples: None,
            measured: s.completed.len() as u32,
            missing: s.unavailable.len() as u32,
            total: s.queue.len() as u32,
            finished: s.state == Advance::Complete,
            metrics: vec![Metric {
                name: "loopback",
                unit: "samples",
                value: Some(4.),
                spread: None,
                range: None,
                basis: "raw",
                state: MeasureState::Measured,
            }],
        }
    }
    #[test]
    fn stopped_only_exports_accepted_rows_and_keeps_the_original_run() {
        roundtrip_accepted_rows();
    }
    include!("measure_result_end_note_tests.rs");
    fn roundtrip_accepted_rows() -> (Vec<u8>, String) {
        let mut s = session(21);
        s.context.host = "Studio Pro.exe".into();
        let mut cursor = Cursor::default();
        assert!(cursor.collect(&s).is_none());
        accept(&mut s, 1);
        let mut point = accept(&mut s, 2);
        let gap = s.next_cell().unwrap();
        assert_eq!(
            s.unavailable_before_prepare(gap, "no witness".into()),
            Advance::More
        );
        point.missing = 1;
        point.metrics[0].value = Some(-23.75);
        point.metrics[0].spread = Some(0.125);
        let part = cursor.collect(&s).unwrap();
        assert!(cursor.collect(&s).is_none());
        let mut file = part.begin().unwrap();
        file.append(part, point).unwrap();
        assert!(!file.can_present(21, false));
        assert!(!file.can_present(22, true));
        assert!(file.can_present(21, true));
        s.context.project_hash = "later-project".into();
        let data = file.export("試験の組, =1", 1, &[]).unwrap();
        let dir = tempfile::tempdir().unwrap();
        let json_path = dir.path().join("測定.hyphameasure");
        let csv_path = dir.path().join("測定.csv");
        std::fs::write(&json_path, &data.json).unwrap();
        std::fs::write(&csv_path, &data.csv).unwrap();
        let json = std::fs::read(&json_path).unwrap();
        let csv = std::fs::read_to_string(&csv_path).unwrap();
        assert_eq!(json, data.json);
        assert_eq!(csv, data.csv);
        let exported: serde_json::Value = serde_json::from_slice(&json).unwrap();
        assert_eq!(exported["context"]["host"], "Studio Pro");
        assert_eq!(exported["context"]["daw_version"], "test-version");
        assert_eq!(s.context.host, "Studio Pro.exe");
        let doc: Value = serde_json::from_slice(&data.json).unwrap();
        assert_eq!(doc["schema"], "hypha.auto.v2");
        assert_eq!(doc["context"]["run"], 21);
        assert_eq!(doc["context"]["project_hash"], "fixture-project");
        assert_eq!(doc["context"]["pre_instance_id"], "fixture-pre");
        assert_eq!(doc["context"]["post_instance_id"], "fixture-post");
        assert!(doc["context"].get("ticket").is_none());
        assert_eq!(doc["pair_name"], "試験の組, =1");
        assert_eq!(doc["reports"]["2"]["stage_run"], 49);
        assert_eq!(
            doc["reports"]["2"]["metrics"][0]["value"].as_f64(),
            Some(-23.75)
        );
        assert_eq!(
            doc["reports"]["2"]["metrics"][0]["spread"].as_f64(),
            Some(0.125)
        );
        let metric = csv
            .split("\r\n")
            .map(|line| line.split(',').collect::<Vec<_>>())
            .find(|cols| cols.get(1) == Some(&"2") && cols.get(9) == Some(&"loopback"))
            .unwrap();
        assert_columns(&csv, &metric);
        assert_eq!(&metric[10..13], &["samples", "-23.75", "0.125"]);
        assert_eq!(doc["reports"]["2"]["last_take"], 4);
        assert_eq!(doc["stopped"], true);
        assert_eq!(doc["completed"].as_object().unwrap().len(), 2);
        assert_eq!(doc["unavailable"]["3"], "no witness");
        assert_eq!(doc["states"][2], "not_measured");
        assert_eq!(doc["states"][3], "not_measured");
        assert!(!data.csv.contains("試験"));
        assert!(data.csv.lines().all(|line| line.split(',').count() == 26));
        assert!(data
            .csv
            .lines()
            .skip(1)
            .all(|line| line.starts_with(&data.png_identity.1)));
        assert!(data.csv.contains(",0,measured,capture_gain,dB,0,"));
        assert!(data.csv.contains(",3,,,,,,,not_measured,"));
        assert_eq!(
            data.csv.lines().next().unwrap().split(',').nth_back(1),
            Some("reason")
        );
        let unavailable = data
            .csv
            .lines()
            .find(|row| row.contains(",3,,,,,,,not_measured,"))
            .unwrap();
        assert_eq!(
            unavailable.split(',').nth_back(1),
            doc["unavailable"]["3"].as_str()
        );
        let measured = data
            .csv
            .lines()
            .find(|row| row.contains(",0,measured,capture_gain,dB,0,"))
            .unwrap();
        assert_eq!(measured.split(',').nth_back(1), Some(""));
        assert!(!data.csv.contains("later-project"));
        assert!(file.export("no time", 0, &[]).is_none());
        assert!(s.export().is_none());
        s.stop();
        assert!(s.export().is_some());
        (json, csv)
    }
    #[cfg(unix)]
    include!("measure_result_bundle_locale_tests.rs");
    include!("measure_result_unread_tests.rs");

    #[test]
    fn reject_cross_run_skipped_or_changed_receipt() {
        for n in 0..7 {
            let mut s = session(21);
            accept(&mut s, 1);
            let mut point = accept(&mut s, 2);
            let part = Cursor::default().collect(&s).unwrap();
            let mut file = part.begin().unwrap();
            match n {
                0 => point.last_take += 1,
                1 => point.pair_epoch += 1,
                2 => point.plan_id += 1,
                3 => point.session += 1,
                4 => point.digest[0] ^= 1,
                5 => point.finished = true,
                _ => point.total += 1,
            }
            assert!(file.append(part, point).is_none());
            assert!(!file.can_present(21, true));
        }
    }
    #[test]
    fn grid_reports_are_incremental_and_keep_the_whole_frequency_axis() {
        // A single action; no audio. 29 frequencies × 5 target levels.
        // Use the resolved frequency and the original identity on every receipt.
        let mut s = session(37);
        let mut cursor = Cursor::default();
        accept(&mut s, 1);
        let mut first = accept(&mut s, 2);
        while let Some(cell @ Cell::Single(Family::Sweep | Family::Pink)) = s.next_cell() {
            assert_eq!(
                s.unavailable_before_prepare(cell, "fixture gap".into()),
                Advance::More
            );
        }
        first.missing = s.unavailable.len() as u32;
        let part = cursor.collect(&s).unwrap();
        let mut file = part.begin().unwrap();
        file.append(part, first).unwrap();
        let mut count = 0;
        while let Some(Cell::Gain(..)) = s.next_cell() {
            let mut point = accept(&mut s, 5 + 3 * count);
            point.kind = 11;
            point.metrics = vec![Metric {
                name: "gain",
                unit: "dB",
                value: Some(0.),
                spread: Some(0.),
                range: None,
                basis: "aligned",
                state: MeasureState::Measured,
            }];
            count += 1;
            if count == 145 {
                while let Some(cell) = s.next_cell() {
                    assert_ne!(
                        s.unavailable_before_prepare(cell, "fixture gap".into()),
                        Advance::Rejected
                    );
                }
                point.finished = true;
                point.total = s.counts().1 as u32;
                point.missing = point.total - point.measured;
            }
            file.append(cursor.collect(&s).unwrap(), point).unwrap();
        }
        assert_eq!(count, 145);
        assert!(file.can_present(37, false));
        let saved = file.export("grid fixture", 1, &[]).unwrap();
        let doc: Value = serde_json::from_slice(&saved.json).unwrap();
        assert_eq!(doc["completed"].as_object().unwrap().len(), 147);
        assert_eq!(doc["reports"].as_object().unwrap().len(), 146);
        assert_eq!(doc["reports"]["149"]["last_take"], 439);
        assert_eq!(doc["states"][2], "not_measured");
        assert_eq!(doc["states"][148], "measured");
        assert_eq!(doc["states"][149], "not_measured");
        assert_eq!(
            saved
                .csv
                .lines()
                .filter(|line| line.contains(",measured,gain,dB,0,0,aligned,"))
                .count(),
            145
        );
    }

    #[test]
    fn finished_with_gaps_includes_only_the_original_series() {
        let mut s = session(34);
        let mut cursor = Cursor::default();
        accept(&mut s, 5);
        let first = accept(&mut s, 6);
        let part = cursor.collect(&s).unwrap();
        let mut file = part.begin().unwrap();
        file.append(part, first).unwrap();
        let mut end = accept(&mut s, 9);
        while let Some(cell) = s.next_cell() {
            assert_ne!(
                s.unavailable_before_prepare(cell, "fixture gap".into()),
                Advance::Rejected
            );
        }
        assert_eq!(s.state, Advance::Complete);
        end.finished = true;
        end.total = s.counts().1 as u32;
        end.missing = end.total - end.measured;
        end.kind = 23;
        end.limited_floor = true;
        end.metrics.clear();
        let p = cursor.collect(&s).unwrap();
        assert!(p.begin().is_none());
        file.append(p, end).unwrap();
        assert!(file.can_present(34, false));
        assert!(!file.can_present(34, true));
        let mut line = Curve {
            ordinal: 3,
            plan_id: 91,
            trial: 11,
            row: None,
            reference: "H1".into(),
            band: "L".into(),
            unit: "dB".into(),
            delta_unit: None,
            axis: "Hz",
            basis: "raw",
            bins: vec![Bin {
                x: 1000.,
                pre: None,
                post: None,
                delta: None,
                low: None,
                high: None,
                state: MeasureState::LowCoherence,
                reason: "LOW COHERENCE".into(),
            }],
        };
        let safe = crate::measure_export::OS_JSON_EXACT_INTEGER;
        assert!(file
            .export("fixture", safe, std::slice::from_ref(&line))
            .is_some());
        for invalid_time in [0, safe + 1, safe + 2, u64::MAX] {
            assert!(file
                .export("fixture", invalid_time, std::slice::from_ref(&line))
                .is_none());
        }
        let export = file
            .export("fixture", 1, std::slice::from_ref(&line))
            .unwrap();
        assert!(export.csv.lines().all(|line| line.split(',').count() == 26));
        assert!(export
            .csv
            .contains(",low_coherence,plot,dB,,,raw,1,1000,,,,,"));
        let json: Value = serde_json::from_slice(&export.json).unwrap();
        assert_eq!(json["stopped"], false);
        assert_eq!(
            json["reports"]["3"]["control_state"],
            "verified_digital_zero"
        );
        assert!(export.csv.contains(",verified_digital_zero,control,,,,"));
        assert!(export.csv.contains(",1000,,,,,,Hz,,"));
        assert_eq!(json["curves"][0]["bins"][0]["post"], Value::Null);
        // The old OS AUTO reader accepts an explicit gap, but not null x or an unknown axis.
        line.bins[0].x = f64::NAN;
        assert!(file
            .export("fixture", 1, std::slice::from_ref(&line))
            .is_none());
        line.bins[0].x = 1_000.;
        line.axis = "unknown";
        assert!(file
            .export("fixture", 1, std::slice::from_ref(&line))
            .is_none());
        line.axis = "Hz";
        line.row = Some(f64::INFINITY);
        assert!(file
            .export("fixture", 1, std::slice::from_ref(&line))
            .is_none());
        line.row = None;
        line.bins[0].post = Some(f64::INFINITY);
        assert!(file
            .export("fixture", 1, std::slice::from_ref(&line))
            .is_none());
        line.bins[0].post = None;
        assert!(file
            .export("fixture", 1, std::slice::from_ref(&line))
            .is_some());
        line.trial = 10;
        assert!(file.export("fixture", 1, &[line]).is_none());
    }
}
