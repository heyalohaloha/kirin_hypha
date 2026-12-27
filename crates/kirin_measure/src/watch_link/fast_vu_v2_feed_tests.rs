// Watch worker half of the v2 sidecar. Synthetic producers only: the checkpoint
// slot gets explicit 49-point blocks and the presentation slot gets independent
// fixture observations. Clocks are passed in; nothing here sleeps or polls.
use super::*;
use crate::watch_snapshot_lease::{owner_marker_path, WatchSnapshotLease};
use serde_json::Value;
use std::collections::{BTreeMap, BTreeSet};
use std::fs::{OpenOptions, TryLockError};

const T0: u64 = 40_000_000_000; // bound-clock ns of the first callback
const WALL: u64 = 1_766_100_000_000; // local Unix ms at T0
const MS: u64 = 1_000_000;
const SESSION: &str = "daw-sess_1";
const INSTANCE: &str = "inst_7";
// The exact v1 bytes the worker wrote for the same owner; v2 never touches them.
const V1: &[u8] = br#"{"v":1,"owner":"x","seq":3,"sampled_at_ms":12345,"channels":2,"ahead_seconds":0.0,"position":[0.2,0.2],"velocity":[0.0,0.0]}"#;

struct Place {
    _temp: tempfile::TempDir,
    instance: PathBuf,
    facts: V2Scope,
}

struct Owner {
    lease: WatchSnapshotLease,
    marker: PathBuf,
    id: uuid::Uuid,
}

impl Owner {
    fn v1(&self) -> Vec<u8> {
        std::fs::read(self.marker.with_extension("vu.json")).unwrap()
    }
    fn v2(&self) -> Option<(Vec<u8>, Value)> {
        let bytes = std::fs::read(self.marker.with_extension("vu2.json")).ok()?;
        let value = serde_json::from_slice(&bytes).unwrap();
        Some((bytes, value))
    }
}

fn place(post: bool) -> Place {
    let temp = tempfile::tempdir().unwrap();
    let instance = temp.path().canonicalize().unwrap().join(INSTANCE);
    std::fs::create_dir_all(&instance).unwrap();
    let facts = V2Scope {
        host_pid: crate::current_host_process_id(),
        session: SESSION.into(),
        post,
    };
    Place {
        _temp: temp,
        instance,
        facts,
    }
}

fn owner(place: &Place) -> Owner {
    let mut lease = WatchSnapshotLease::new();
    lease.bind(&place.instance).unwrap();
    let marker = owner_marker_path(&place.instance, lease.owner_id()).unwrap();
    let id = uuid::Uuid::parse_str(lease.owner_id()).unwrap();
    std::fs::write(marker.with_extension("vu.json"), V1).unwrap();
    Owner { lease, marker, id }
}

// The same affirmative lock evidence as the worker's live-lease check.
fn held(marker: &Path) -> bool {
    OpenOptions::new()
        .read(true)
        .write(true)
        .open(marker)
        .is_ok_and(|file| matches!(file.try_lock(), Err(TryLockError::WouldBlock)))
}

fn checkpoints(generation: u64, k: u64, rate: u32, frames: u32, channels: u8) -> LiveVuCheckpoints {
    let stereo = channels == 2;
    LiveVuCheckpoints {
        generation,
        callback_ns: T0 + k * u64::from(frames) * 1_000_000_000 / u64::from(rate),
        first_frame: k * u64::from(frames),
        frames,
        rate,
        channels,
        points: std::array::from_fn(|i| {
            let level = (i as i32 + 1) * 1_000;
            let offset = (i * frames as usize / POINTS) as i32;
            [
                offset,
                level,
                if stereo { level + 7 } else { 0 },
                -(i as i32),
                if stereo { i as i32 } else { 0 },
            ]
        }),
        end: [50_000, if stereo { 50_007 } else { 0 }, 0, 0],
    }
}

/// One worker tick at `at` ms after T0, with the worker's own fence as `current`.
fn tick(
    w: &mut V2Writer,
    o: Option<&Owner>,
    place: &Place,
    slot: &LargeSlot,
    at: u64,
    newest_ns: u64,
) {
    let route = o.map(|o| V2Route {
        marker: &o.marker,
        owner: o.id,
        facts: &place.facts,
    });
    let current = || o.is_some_and(|o| held(&o.marker));
    w.sync(route, slot, T0 + at * MS, newest_ns, || WALL + at, current);
}

// The independent host report: frame `frame` was presented at `at` ms after T0.
fn shown(slot: &LargeSlot, generation: u64, callback_ns: u64, at: u64, frame: u64) {
    slot.observe(generation, callback_ns, T0 + at * MS, frame);
}

#[test]
fn large_callbacks_publish_49_points_beside_unchanged_v1() {
    for rate in [44_100u32, 48_000, 96_000] {
        for frames in [16_384u32, 32_768] {
            for channels in [1u8, 2] {
                let post = channels == 2;
                let place = place(post);
                let o = owner(&place);
                let slot = LargeSlot::default();
                let mut w = V2Writer::default();
                // The same callback ingress as `checkpoints` computes for callback k.
                let ingress = |k: u64| k * u64::from(frames) * 1_000_000_000 / u64::from(rate);
                let (mut k, mut last_seq) = (0, 0);
                let mut stamps = BTreeMap::new();
                let mut visible = BTreeSet::new();
                slot.publish(Some(&checkpoints(1, 0, rate, frames, channels)));
                for at in (16..=1_000u64).step_by(16) {
                    while ingress(k + 1) <= at * MS {
                        k += 1;
                        slot.publish(Some(&checkpoints(1, k, rate, frames, channels)));
                    }
                    shown(
                        &slot,
                        1,
                        T0 + ingress(k),
                        at - 1,
                        (at - 1) * u64::from(rate) / 1_000,
                    );
                    tick(&mut w, Some(&o), &place, &slot, at, T0 + ingress(k));
                    assert_eq!(
                        o.v1(),
                        V1,
                        "v1 bytes stay exactly as the v1 writer left them"
                    );
                    let (bytes, p) = o.v2().expect("a ready packet while presentation is fresh");
                    assert!(bytes.len() <= 4096);
                    let seq = p["seq"].as_u64().unwrap();
                    assert!(seq >= last_seq);
                    last_seq = seq;
                    assert_eq!(p["v"], 2);
                    assert_eq!(p["kind"], "watch-vu-checkpoints");
                    assert_eq!(p["state"], "ready");
                    assert_eq!(p["owner"], o.id.hyphenated().to_string());
                    let role = if post { "POST" } else { "PRE" };
                    assert_eq!(
                        p["scope"],
                        serde_json::json!([std::process::id(), SESSION, INSTANCE, role])
                    );
                    assert_eq!(
                        (p["rate"].as_u64(), p["channels"].as_u64()),
                        (Some(rate.into()), Some(channels.into()))
                    );
                    let points = p["points"].as_array().unwrap();
                    assert_eq!(points.len(), 49);
                    assert_eq!(points[0][0], 0);
                    assert!(points
                        .windows(2)
                        .all(|pair| pair[0][0].as_u64() < pair[1][0].as_u64()));
                    assert!(points
                        .iter()
                        .all(|r| r[0].as_u64().unwrap() < u64::from(frames)));
                    assert!(channels == 2 || points.iter().all(|r| r[2] == 0 && r[4] == 0));
                    assert_eq!(p["end"][0], 50_000);
                    let callback = p["callback"].as_array().unwrap();
                    let (id, first) =
                        (callback[0].as_u64().unwrap(), callback[2].as_u64().unwrap());
                    assert_eq!(callback[3], frames);
                    let original = callback[1].as_u64().unwrap();
                    let stamp = *stamps.entry(id).or_insert(original);
                    assert_eq!(
                        callback[1], stamp,
                        "a callback's original stamp never changes"
                    );
                    assert_eq!(p["progress"][0], "host-presentation");
                    let confirmed = p["progress"][2].as_u64().unwrap() - first;
                    // Kirin OS shows the last measured offset at or before the confirmed frame.
                    let offset = points
                        .iter()
                        .map(|r| r[0].as_u64().unwrap())
                        .take_while(|offset| *offset <= confirmed)
                        .last()
                        .unwrap();
                    visible.insert((id, offset));
                }
                assert!(stamps.len() >= 2, "more than one real callback in 1 s");
                assert!(
                    visible.len() > 30,
                    "rate={rate} frames={frames} ch={channels}: {} distinct measured points in 1 s",
                    visible.len()
                );
            }
        }
    }
}

#[test]
fn v2_leaves_with_its_permission_route_or_worker_and_v1_stays() {
    let place = place(false);
    let a = owner(&place);
    let b = owner(&place);
    let slot = LargeSlot::default();
    let mut w = V2Writer::default();
    slot.publish(Some(&checkpoints(1, 0, 48_000, 16_384, 2)));
    let ready = |w: &mut V2Writer, o: Option<&Owner>, at: u64| {
        shown(&slot, 1, T0, at - 1, (at - 1) * 48);
        tick(w, o, &place, &slot, at, T0);
    };
    ready(&mut w, Some(&a), 10);
    assert_eq!(a.v2().unwrap().1["seq"], 1);
    // The worker passes no route once its own v1 file is gone or not allowed.
    ready(&mut w, None, 20);
    assert!(a.v2().is_none());
    ready(&mut w, Some(&a), 30);
    assert_eq!(
        a.v2().unwrap().1["seq"],
        2,
        "same scope keeps a monotonic sequence"
    );
    // Another route (owner) is a new scope: the old file goes before the new one.
    ready(&mut w, Some(&b), 40);
    assert!(a.v2().is_none());
    assert_eq!(b.v2().unwrap().1["seq"], 1);
    // The lease ends: the next tick removes it, even with fresh proof.
    let Owner { lease, marker, id } = b;
    drop(lease);
    let b = Owner {
        lease: WatchSnapshotLease::new(),
        marker,
        id,
    };
    ready(&mut w, Some(&b), 50);
    assert!(b.v2().is_none());
    // The worker ends (drop, as after `run` returns or unwinds).
    ready(&mut w, Some(&a), 60);
    assert!(a.v2().is_some());
    drop(w);
    assert!(a.v2().is_none());
    assert_eq!(a.v1(), V1);
    // The explicit end-of-run withdraw is the same removal.
    let mut w = V2Writer::default();
    ready(&mut w, Some(&a), 70);
    assert!(a.v2().is_some());
    w.withdraw();
    assert!(a.v2().is_none());
    assert_eq!(a.v1(), V1);
}

#[test]
fn small_or_missing_blocks_write_no_v2_and_remove_the_old_one() {
    let case = |setup: &dyn Fn(&LargeSlot)| {
        let place = place(true);
        let o = owner(&place);
        let slot = LargeSlot::default();
        let mut w = V2Writer::default();
        setup(&slot);
        shown(&slot, 1, T0, 9, 9 * 48);
        tick(&mut w, Some(&o), &place, &slot, 10, T0);
        assert_eq!(o.v1(), V1);
        let found = o.v2().is_some();
        (place, o, slot, w, found)
    };
    // Today's production state: no 49-point producer at all.
    assert!(!case(&|_| {}).4);
    // A small callback cannot carry a v2 block even if one were stored.
    for frames in [512, 2_048, 4_096, 8_192] {
        assert!(
            !case(&|slot| {
                slot.publish(Some(&LiveVuCheckpoints {
                    frames,
                    ..checkpoints(1, 0, 48_000, 16_384, 2)
                }))
            })
            .4
        );
    }
    let large = |slot: &LargeSlot| slot.publish(Some(&checkpoints(1, 0, 48_000, 16_384, 2)));
    // A later callback without a 49-point block (small buffer, stop) removes the file.
    let (place, o, slot, mut w, found) = case(&large);
    assert!(found);
    slot.publish(None);
    shown(&slot, 1, T0, 19, 19 * 48);
    tick(&mut w, Some(&o), &place, &slot, 20, T0);
    assert!(o.v2().is_none());
    // A newer v1 callback while the slot still holds the old large block.
    let (place, o, slot, mut w, found) = case(&large);
    assert!(found);
    shown(&slot, 1, T0, 19, 19 * 48);
    tick(&mut w, Some(&o), &place, &slot, 20, T0 + 5 * MS);
    assert!(o.v2().is_none());
    // No fresh presentation: kept up to 75 ms after its proof, then removed.
    let (place, o, slot, mut w, found) = case(&large);
    assert!(found);
    tick(&mut w, Some(&o), &place, &slot, 84, T0);
    assert!(o.v2().is_some());
    tick(&mut w, Some(&o), &place, &slot, 85, T0);
    assert!(o.v2().is_none());
    assert_eq!(o.v1(), V1);
}

#[test]
fn scope_comes_only_from_the_admitted_watch_json() {
    let pid = crate::current_host_process_id();
    let owner = "3f1c2a4e-5b6d-4e7f-8a9b-0c1d2e3f4a5b";
    let watch = Path::new("/project/inst_7/pre.json");
    let json = |instance: &str, session: &str, pid: u32, owner: &str| {
        serde_json::json!({
            "v": 2, "role": "PRE", "signal_state": "active", "instance_id": instance,
            "daw_session_id": session, "host_process_id": pid, "watch_owner_id": owner,
        })
        .to_string()
    };
    assert_eq!(
        V2Scope::from_watch(&json(INSTANCE, SESSION, pid, owner), watch, owner, true),
        Some(V2Scope {
            host_pid: pid,
            session: SESSION.into(),
            post: true,
        })
    );
    for wrong in [
        json("inst_8", SESSION, pid, owner),
        json(INSTANCE, "", pid, owner),
        json(INSTANCE, "a/b", pid, owner),
        json(INSTANCE, SESSION, pid.wrapping_add(1), owner),
        json(
            INSTANCE,
            SESSION,
            pid,
            "3f1c2a4e-5b6d-4e7f-8a9b-0c1d2e3f4a5c",
        ),
        "{".into(),
    ] {
        assert_eq!(
            V2Scope::from_watch(&wrong, watch, owner, false),
            None,
            "{wrong}"
        );
    }
}

#[test]
fn clock_conversion_never_retimes_or_rounds_a_proof_younger() {
    assert_eq!(to_observed_epoch_ms(T0, T0 + 1, WALL), None);
    assert_eq!(to_observed_epoch_ms(T0, T0, WALL), Some(WALL));
    assert_eq!(to_observed_epoch_ms(T0, T0 - 1, WALL), Some(WALL - 1));
    assert_eq!(
        to_observed_epoch_ms(T0, T0 - 75 * MS, WALL),
        Some(WALL - 75)
    );
    assert_eq!(
        to_observed_epoch_ms(T0, T0 - 75 * MS - 1, WALL),
        Some(WALL - 76)
    );
    assert_eq!(
        to_observed_epoch_ms(T0, T0 - 100 * MS, WALL),
        Some(WALL - 100)
    );
    assert_eq!(
        to_observed_epoch_ms(T0, T0 - 100 * MS - 1, WALL),
        Some(WALL - 101)
    );
    assert_eq!(to_observed_epoch_ms(T0, T0 - MS, 1), None);
    assert_eq!(to_observed_epoch_ms(T0, T0 - 2 * MS, 1), None);
}

#[test]
fn large_block_without_current_independent_observation_leaves_v1_only() {
    for frames in [16_384, 32_768] {
        for rate in [44_100, 48_000, 96_000] {
            for (at, observed, expected) in [
                (80, None, false),
                (80, Some(80 * MS + 1), false),
                (80, Some(5 * MS - 1), false),
                (80, Some(5 * MS), true),
                (100, Some(99 * MS), true),
                (101, Some(100 * MS), false),
            ] {
                let place = place(false);
                let o = owner(&place);
                let slot = LargeSlot::default();
                let mut w = V2Writer::default();
                slot.publish(Some(&checkpoints(1, 0, rate, frames, 2)));
                if let Some(observed) = observed {
                    // Explicit fixture evidence, never arithmetic from the callback start.
                    slot.observe(1, T0, T0 + observed, 64);
                }
                tick(&mut w, Some(&o), &place, &slot, at, T0);
                assert_eq!(o.v1(), V1);
                assert_eq!(
                    o.v2().is_some(),
                    expected,
                    "{rate} {frames} {at} {observed:?}"
                );
            }
        }
    }
}

// The standalone 49-point fixture has a v1 file continuously present. This
// contrast supplies the real worker's v1 eligibility lifetime (<75 ms) plus
// genuinely separate fixture observations; never derives one from the other.
#[test]
fn n878_cadence_v2_requires_its_own_v1_route_and_independent_proof() {
    for frames in [64u32, 512, 2048, 8192, 16_384, 32_768] {
        for independent in [false, true] {
            let p = place(false);
            let o = owner(&p);
            let slot = LargeSlot::default();
            let mut w = V2Writer::default();
            let supported = matches!(frames, 16_384 | 32_768);
            let mut k = 0;
            let mut seen = 0;
            let mut commits = Vec::new();
            let mut max_proof_ms = 0;
            let ingress = |i| i * u64::from(frames) * 1_000_000_000 / 48_000;
            // Small blocks actively retire the large slot in the native producer.
            if supported {
                slot.publish(Some(&checkpoints(1, 0, 48_000, frames, 2)));
            } else {
                slot.publish(None);
            }
            for at in (16..=1_000).step_by(16) {
                while ingress(k + 1) + MS <= at * MS {
                    k += 1;
                    if supported {
                        slot.publish(Some(&checkpoints(1, k, 48_000, frames, 2)));
                    }
                }
                // Replay separately observed host-progress fixture values, not a sensor,
                // timing signed-off by a host, or a product producer for these values.
                if independent {
                    shown(&slot, 1, T0 + ingress(k), at - 1, (at - 1) * 48);
                }
                let fresh_v1 = at * MS - ingress(k) < 75 * MS;
                tick(
                    &mut w,
                    fresh_v1.then_some(&o),
                    &p,
                    &slot,
                    at,
                    T0 + ingress(k),
                );
                if let Some((_, packet)) = o.v2() {
                    assert!(fresh_v1 && independent && supported);
                    let seq = packet["seq"].as_u64().unwrap();
                    assert!(seq >= seen);
                    if seq > seen {
                        seen = seq;
                        commits.push(at);
                        max_proof_ms =
                            max_proof_ms.max(WALL + at - packet["progress"][1].as_u64().unwrap());
                    }
                }
                assert_eq!(o.v1(), V1, "the v2 fixture must not modify legacy bytes");
            }
            let gap = commits.windows(2).map(|w| w[1] - w[0]).max();
            if independent && supported {
                assert!(!commits.is_empty() && commits.len() < 30);
                assert!(gap.unwrap() > 100 && max_proof_ms == 1);
            } else {
                assert!(commits.is_empty() && seen == 0);
            }
            println!(
                "N878_V2 {frames} {independent} {} {} {}",
                commits.len(),
                gap.map_or("-".into(), |g| g.to_string()),
                if commits.is_empty() {
                    "-".into()
                } else {
                    max_proof_ms.to_string()
                }
            );
        }
    }
}

#[path = "fast_vu_v2_generation_tests.rs"]
mod generation_tests;
