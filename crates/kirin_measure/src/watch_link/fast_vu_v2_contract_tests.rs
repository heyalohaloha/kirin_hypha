use super::*;
use serde_json::Value;
fn scope() -> Scope {
    Scope {
        host_pid: 17,
        raw_daw_session: "fixture-session".into(),
        instance: "pre0".into(),
        post: false,
        owner: "017110b0-b100-4000-9000-110010011111".into(),
    }
}
fn block(
    generation: u64,
    callback_id: u64,
    ms: u64,
    first: u64,
    rate: u32,
    frames: u32,
    channels: u8,
) -> Block {
    Block {
        generation,
        callback_id,
        callback_ms: ms,
        first,
        rate,
        frames,
        channels,
        points: std::array::from_fn(|i| {
            [
                (i * frames as usize / POINTS) as i32,
                i as i32,
                if channels == 2 { 2 + i as i32 } else { 0 },
                -(i as i32),
                0,
            ]
        }),
        end: [100, if channels == 2 { 100 } else { 0 }, 0, 0],
    }
}
fn present<'a>(scope: &'a Scope, block: &Block, time: u64, frame: u64) -> HostPresentation<'a> {
    HostPresentation {
        scope,
        generation: block.generation,
        callback_id: block.callback_id,
        observed_ms: time,
        presented_frame: frame,
    }
}
fn step(
    s: &Sender,
    scope: &Scope,
    block: &Block,
    now: u64,
    proof: &HostPresentation<'_>,
) -> Option<(Vec<u8>, Sender)> {
    s.candidate(
        scope,
        now,
        Notice::Present {
            block,
            witness: proof,
        },
    )
}
#[test]
fn every_rate_buffer_channel_has_49_distinct_points_and_a_separate_end() {
    let scope = scope();
    for rate in [44100, 48000, 96000] {
        for frames in [16384, 32768] {
            for channels in [1, 2] {
                let b = block(1, 1, 1_000, 0, rate, frames, channels);
                let witness = present(&scope, &b, 1_010, 0);
                let (bytes, _) = step(&Sender::default(), &scope, &b, 1_011, &witness).unwrap();
                let data: Value = serde_json::from_slice(&bytes).unwrap();
                assert_eq!(bytes.len().min(4096), bytes.len());
                assert_eq!(data["kind"], "watch-vu-checkpoints");
                assert_eq!(data["scope"], json!([17, "fixture-session", "pre0", "PRE"]));
                assert_eq!(data["points"].as_array().unwrap().len(), 49);
                assert_eq!(data["callback"], json!([1, 1000, 0, frames]));
                assert_eq!(data["progress"], json!(["host-presentation", 1010, 0]));
                assert_eq!(data["end"][0], 100);
                assert_ne!(data["points"][48][1], data["end"][0]);
            }
        }
    }
}

#[test]
fn independent_fresh_progress_retains_more_than_30_distinct_measured_points_per_second() {
    let scope = scope();
    let (rate, frames) = (44100u32, 32768u32);
    let mut s = Sender::default();
    let mut reached = std::collections::BTreeSet::new();
    let mut samples = 0;
    // Deliberately independent synthetic presentation observations: the sender never computes
    // these positions or timestamps from its callback origin and never revises that origin.
    for callback in [0u64, 1] {
        let b = block(
            1,
            callback + 1,
            1_000 + callback * 743,
            callback * u64::from(frames),
            rate,
            frames,
            2,
        );
        for sample in 0..if callback == 0 { 49 } else { 16 } {
            let proof = present(
                &scope,
                &b,
                1_006 + callback * 743 + sample * 15,
                b.first + b.points[sample as usize][0] as u64,
            );
            if proof.observed_ms >= 2000 {
                continue;
            }
            let (out, next) = step(&s, &scope, &b, proof.observed_ms + 1, &proof).unwrap();
            let data: Value = serde_json::from_slice(&out).unwrap();
            assert_eq!(data["callback"][1], b.callback_ms);
            let id = b.first + b.points[sample as usize][0] as u64;
            assert!(reached.insert(id));
            assert_eq!(data["progress"][2], id);
            assert!(data["seq"].as_u64().unwrap() > s.seq);
            samples += 1;
            s = next;
        }
    }
    assert!(samples > 30 && reached.len() == samples);
}

#[test]
fn future_stale_old_generation_and_wrong_identity_never_get_ready() {
    let scope = scope();
    let b = block(2, 2, 1_000, 100, 48000, 16384, 2);
    let base = Sender::default();
    for (now, stamp, frame) in [
        (1074, 1075, 100),
        (1100, 1024, 100),
        (1101, 1080, 100),
        (1060, 1050, 99),
        (1060, 1050, 16485),
    ] {
        assert!(step(&base, &scope, &b, now, &present(&scope, &b, stamp, frame)).is_none());
    }
    let mut other = scope.clone();
    other.post = true;
    assert!(step(&base, &scope, &b, 1060, &present(&other, &b, 1050, 100)).is_none());
    let mut other = scope.clone();
    other.instance = "not-our-instance".into();
    assert!(step(&base, &scope, &b, 1060, &present(&other, &b, 1050, 100)).is_none());
    let mut other = scope.clone();
    other.owner = "117110b0-b100-4000-9000-110010011111".into();
    assert!(step(&base, &scope, &b, 1060, &present(&other, &b, 1050, 100)).is_none());
    let (_, s0) = step(&base, &scope, &b, 1060, &present(&scope, &b, 1050, 100)).unwrap();
    assert!(step(&s0, &scope, &b, 1070, &present(&scope, &b, 1050, 101)).is_none());
    assert!(step(&s0, &scope, &b, 1070, &present(&scope, &b, 1060, 100)).is_none());
    let mut changed = b.clone();
    changed.end[0] += 1;
    assert!(step(
        &s0,
        &scope,
        &changed,
        1070,
        &present(&scope, &changed, 1060, 101)
    )
    .is_none());
    let mut changed = b.clone();
    changed.points[2][0] = changed.points[1][0];
    assert!(step(
        &base,
        &scope,
        &changed,
        1060,
        &present(&scope, &changed, 1050, 100)
    )
    .is_none());
    for reason in [
        Waiting::Stopped,
        Waiting::Seek,
        Waiting::Format,
        Waiting::Authority,
        Waiting::ClockUnavailable,
    ] {
        assert!(s0
            .candidate(
                &scope,
                1070,
                Notice::Wait {
                    generation: 2,
                    reason
                }
            )
            .is_none());
        let (bytes, s) = s0
            .candidate(
                &scope,
                1070,
                Notice::Wait {
                    generation: 3,
                    reason,
                },
            )
            .unwrap();
        let waiting: Value = serde_json::from_slice(&bytes).unwrap();
        assert_eq!(waiting["state"], "waiting");
        assert!(waiting.get("points").is_none() && waiting.get("end").is_none());
        assert!(step(&s, &scope, &b, 1070, &present(&scope, &b, 1060, 101)).is_none());
        let new = block(4, 1, 2_000, 0, 44100, 32768, 1);
        assert!(step(&s, &scope, &new, 2011, &present(&scope, &new, 2010, 0)).is_some());
    }
}

#[test]
fn off_route_revocation_and_atomic_output_do_not_change_legacy_bytes() {
    let scope = scope();
    let root = tempfile::tempdir().unwrap();
    let canonical = root.path().canonicalize().unwrap();
    let dir = canonical.join("one_project/pre0/.watch_owners");
    std::fs::create_dir_all(&dir).unwrap();
    let marker = dir.join(format!("{}.lease", scope.owner));
    std::fs::write(&marker, b"fixture-marker").unwrap();
    let legacy = marker.with_extension("vu.json");
    let bytes=br#"{"v":1,"owner":"017110b0-b100-4000-9000-110010011111","seq":7,"sampled_at_ms":80,"channels":2,"ahead_seconds":0.11,"position":[0.25,0.5],"velocity":[0.0,0.1]}"#;
    std::fs::write(&legacy, bytes).unwrap();
    let mut s = Sender::default();
    let b = block(1, 1, 1_000, 0, 48000, 32768, 2);
    let proof = present(&scope, &b, 1010, 0);
    let fake_guard = std::cell::Cell::new(0);
    assert!(!s
        .publish(
            &canonical,
            &marker,
            &scope,
            || 1011,
            Notice::Present {
                block: &b,
                witness: &proof
            },
            || false
        )
        .unwrap());
    assert_eq!(s.seq, 0);
    assert!(s
        .publish(
            &canonical,
            &marker,
            &scope,
            || 1011,
            Notice::Present {
                block: &b,
                witness: &proof
            },
            || {
                fake_guard.set(fake_guard.get() + 1);
                fake_guard.get() == 1
            }
        )
        .is_err());
    assert_eq!(s.seq, 0);
    let reads = std::cell::Cell::new(0);
    assert!(s
        .publish(
            &canonical,
            &marker,
            &scope,
            || {
                reads.set(reads.get() + 1);
                if reads.get() == 1 {
                    1011
                } else {
                    1090
                }
            },
            Notice::Present {
                block: &b,
                witness: &proof
            },
            || true
        )
        .is_err());
    assert_eq!(
        s.seq, 0,
        "expiration at actual rename has no acknowledged seq"
    );
    let other = dir.join("another.lease");
    std::fs::write(&other, b"fixture").unwrap();
    assert!(!s
        .publish(
            &canonical,
            &other,
            &scope,
            || 1011,
            Notice::Present {
                block: &b,
                witness: &proof
            },
            || true
        )
        .unwrap());
    assert!(s
        .publish(
            &canonical,
            &marker,
            &scope,
            || 1011,
            Notice::Present {
                block: &b,
                witness: &proof
            },
            || true
        )
        .unwrap());
    let path = marker.with_extension("vu2.json");
    assert!(path.is_file());
    assert_eq!(std::fs::read(&legacy).unwrap(), bytes);
    let old = std::fs::read(&path).unwrap();
    assert!(!s
        .publish(
            &canonical,
            &marker,
            &scope,
            || 1012,
            Notice::Wait {
                generation: 2,
                reason: Waiting::Authority
            },
            || false
        )
        .unwrap());
    assert_eq!(std::fs::read(&path).unwrap(), old); // Reader independently revokes permission.
    assert!(s
        .publish(
            &canonical,
            &marker,
            &scope,
            || 1012,
            Notice::Wait {
                generation: 2,
                reason: Waiting::Seek
            },
            || true
        )
        .unwrap());
    let packet: Value = serde_json::from_slice(&std::fs::read(&path).unwrap()).unwrap();
    assert_eq!(packet["state"], "waiting");
    assert_eq!(std::fs::read(&legacy).unwrap(), bytes);
    #[cfg(unix)]
    {
        let target = canonical.join("not-overwritten");
        std::fs::write(&target, b"not ours").unwrap();
        std::fs::remove_file(&path).unwrap();
        std::os::unix::fs::symlink(&target, &path).unwrap();
        assert!(!s
            .publish(
                &canonical,
                &marker,
                &scope,
                || 1013,
                Notice::Wait {
                    generation: 3,
                    reason: Waiting::Format
                },
                || true
            )
            .unwrap());
        assert_eq!(std::fs::read(&target).unwrap(), b"not ours");
    }
}

#[path = "fast_vu_v2_contract_os_tests.rs"]
mod os_receiver;
