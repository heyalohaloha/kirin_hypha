// The OS receiver half of the v2 contract tests, split from
// fast_vu_v2_contract_tests.rs to keep each file within 500 lines.
use super::*;

#[test]
fn contract_to_os_receiver_from_non_rt_worker_with_scope_and_v1_intact() {
    let temp = tempfile::tempdir().unwrap();
    let dir = temp.path().canonicalize().unwrap();
    let s = scope();
    let marker = dir
        .join(&s.instance)
        .join(".watch_owners")
        .join(format!("{}.lease", s.owner));
    std::fs::create_dir_all(marker.parent().unwrap()).unwrap();
    std::fs::write(&marker, []).unwrap();
    let v1 = marker.with_extension("vu.json");
    let v2 = marker.with_extension("vu2.json");
    // Keep the same existing v1 bytes; this seam has no access to the v1 path.
    let legacy=br#"{"v":1,"owner":"017110b0-b100-4000-9000-110010011111","seq":3,"sampled_at_ms":12345,"channels":2,"ahead_seconds":0.0,"position":[0.2,0.2],"velocity":[0.0,0.0]}"#;
    std::fs::write(&v1, legacy).unwrap();
    macro_rules! publish_at {
        ($sender:expr,$frames:expr,$ready:expr,$time:expr,$notice:expr) => {
            $sender
                .publish_at_watch_worker(
                    &dir,
                    &marker,
                    LargeWatchBinding {
                        scope: &s,
                        callback_frames: $frames,
                        reader_ready_for_large_route: $ready,
                    },
                    || $time,
                    $notice,
                    || true,
                )
                .unwrap()
        };
    }
    for (frames, ready) in [(4096, true), (8192, true), (16384, false), (32768, false)] {
        assert!(!publish_at!(
            Sender::default(),
            frames,
            ready,
            12000,
            Notice::Wait {
                generation: 1,
                reason: Waiting::ClockUnavailable
            }
        ));
        assert!(!v2.exists());
        assert_eq!(std::fs::read(&v1).unwrap(), legacy);
    }
    let mut output = Vec::new();
    let mut record = |label, now| {
        output.push(serde_json::json!([
            label,
            now,
            serde_json::from_slice::<Value>(&std::fs::read(&v2).unwrap()).unwrap()
        ]))
    };
    for frames in [16384, 32768] {
        let mut sender = Sender::default();
        let mut b = block(1, 1, 12000, 5000, 48000, frames, 2);
        for (i, p) in b.points.iter_mut().enumerate() {
            p[1] += 100;
            p[2] += 100;
            p[0] = (u32::try_from(i).unwrap() * frames / 49)
                .try_into()
                .unwrap();
        }
        let wrong = HostPresentation {
            scope: &s,
            generation: 1,
            callback_id: 2,
            observed_ms: 12016,
            presented_frame: 5768,
        };
        assert!(!publish_at!(
            sender,
            frames,
            true,
            12016,
            Notice::Present {
                block: &b,
                witness: &wrong
            }
        ));
        let real_boundary_ms = (1000 * u64::from(frames)) / 48000;
        // Independent fixture constructs a device presentation record; it is NOT a native adapter.
        let label = if frames == 16384 {
            "ready-16384"
        } else {
            "ready-32768"
        };
        for i in 1..=real_boundary_ms / 16 {
            let now = 12000 + i * 16;
            let w = HostPresentation {
                scope: &s,
                generation: 1,
                callback_id: 1,
                observed_ms: now,
                presented_frame: 5000 + i * 768,
            };
            assert!(publish_at!(
                sender,
                frames,
                true,
                now,
                Notice::Present {
                    block: &b,
                    witness: &w
                }
            ));
            record(label, now);
        }
        let closed = 12000 + real_boundary_ms + 1;
        assert!(publish_at!(
            sender,
            frames,
            true,
            closed,
            Notice::Wait {
                generation: 2,
                reason: Waiting::ClockUnavailable
            }
        ));
        record(
            if frames == 16384 {
                "wait-16384"
            } else {
                "wait-32768"
            },
            closed,
        );
        let wait_bytes = std::fs::read(&v2).unwrap();
        let wait: Value = serde_json::from_slice(&wait_bytes).unwrap();
        assert_eq!(wait["state"], "waiting");
        assert_eq!(wait["generation"], 2);
        assert_eq!(wait["reason"], "clock-unavailable");
        for key in ["callback", "progress", "points", "end"] {
            assert!(wait.get(key).is_none(), "waiting packet carries {key}");
        }
        let old = HostPresentation {
            scope: &s,
            generation: 1,
            callback_id: 1,
            observed_ms: closed,
            presented_frame: 5000 + u64::from(frames),
        };
        assert!(!publish_at!(
            sender,
            frames,
            true,
            closed,
            Notice::Present {
                block: &b,
                witness: &old
            }
        ));
        assert_eq!(std::fs::read(&v2).unwrap(), wait_bytes);
        assert_eq!(std::fs::read(&v1).unwrap(), legacy);
    }
    if let Some(path) = std::env::var_os("HYPHA_VU_V2_ISOLATED_FIXTURE_OUTPUT") {
        std::fs::write(path, serde_json::to_vec(&output).unwrap()).unwrap();
    }
}
