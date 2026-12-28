use super::super::request_view::REGISTRATION;
use super::*;
use serde_json::json;

const ID: &str = "00000000-0000-4000-8000-000000000001";
const OWNER: &str = "12345678-1234-4321-8000-000000000001";
fn current() -> Now {
    Now {
        target: Target {
            instance_id: "post-a".into(),
            daw_session_id: "take-a".into(),
            host_process_id: 101,
            watch_owner_id: OWNER.into(),
        },
        editor_generation: Some(7),
        window_since: Some(Clock {
            wall_ms: 0,
            mono_ms: 0,
        }),
        visible_page: Some(Page {
            domain: "level".into(),
            page: "summary".into(),
            target: "absolute".into(),
            time_range: None,
        }),
        visible_page_seq: Some(5),
        user_touch_mono_ms: None,
        conditions: Conditions {
            enabled: true,
            ..Default::default()
        },
        clock: Clock {
            wall_ms: 10_010,
            mono_ms: 10,
        },
        deadline_wall_ms: 10_010,
        resume_after_wall_ms: 0,
        enabled_since: Some(Clock {
            wall_ms: 1,
            mono_ms: 0,
        }),
    }
}
fn request() -> Value {
    json!({"version":1,"request_id":ID,"kind":"view/1",
        "target":{"instance_id":"post-a","daw_session_id":"take-a","host_process_id":101,"watch_owner_id":OWNER},
        "issuer":{"product":"kirin-os","device":"test-device","epoch":"boot-1"},
        "issued_at_ms":10000,"ttl_ms":3000,
        "view":{"domain":"time","page":"history","target":"absolute","time_range":"30s"}})
}
fn read(state: &mut State, now: &Now, value: Value, seq: u64) -> Decision {
    let data = serde_json::to_vec(&value).unwrap();
    state.receive(now, Some(VerifiedBytes(&data)), &[REGISTRATION], seq)
}
fn decline(expected: Code, now: Now, data: Value) {
    let mut state = State::default();
    assert!(matches!(read(&mut state,&now,data,10),Decision::Decline(code) if code==expected));
    assert_eq!(
        state.acks().next(),
        Some(&Ack {
            request_id: ID.into(),
            code: expected,
            seq: 10
        })
    );
}
#[test]
fn only_observed_exact_change_is_applied_once_and_replay_preserves_receipt() {
    let mut state = State::default();
    let mut now = current();
    let Decision::Apply(plan) = read(&mut state, &now, request(), 1) else {
        panic!("prepare");
    };
    assert!(state.acks().next().is_none());
    let action = state.take_action(ID, &now, 1).unwrap();
    assert!(state.take_action(ID, &now, 1).is_none());
    let before = now.visible_page.replace(plan.page().clone()).unwrap();
    let seen = Observation {
        target: now.target.clone(),
        editor_generation: 7,
        old: before,
        new: plan.page().clone(),
    };
    assert_eq!(
        state.finish(action, &now, Some(seen), 2).as_deref(),
        Some(&*format!("request:{ID}"))
    );
    for i in 3..=102 {
        assert!(matches!(
            read(&mut state, &now, request(), i),
            Decision::Silent
        ));
        assert!(state.take_action(ID, &now, i).is_none());
    }
    assert_eq!(state.acks().count(), 1);
    assert_eq!(state.acks().next().unwrap().code, Code::Applied);
}
#[test]
fn no_ack_from_rejection_of_untrusted_or_off() {
    let mut state = State::default();
    let mut now = current();
    assert!(matches!(
        state.receive(&now, None, &[REGISTRATION], 1),
        Decision::Silent
    ));
    assert!(matches!(
        state.receive(&now, Some(VerifiedBytes(&[0; 4097])), &[REGISTRATION], 1),
        Decision::Silent
    ));
    now.conditions.enabled = false;
    assert!(!now.permits_read());
    assert!(matches!(
        read(&mut state, &now, request(), 1),
        Decision::Silent
    ));
    assert_eq!(state.acks().count(), 0);
}
#[test]
fn four_identity_values_and_kind_need_exact_match() {
    for (key, value) in [
        ("instance_id", json!("post-b")),
        ("daw_session_id", json!("take-b")),
        ("host_process_id", json!(102)),
        (
            "watch_owner_id",
            json!("32345678-1234-4321-8000-000000000001"),
        ),
    ] {
        let mut data = request();
        data["target"][key] = value;
        decline(Code::NotTarget, current(), data);
    }
    let mut data = request();
    data["kind"] = json!("reference/1");
    decline(Code::Unsupported, current(), data);
    for retired in ["keep/1", "all_keep/1", "record/1", "note/1"] {
        let mut data = request();
        data["kind"] = json!(retired);
        decline(Code::Unsupported, current(), data);
    }
    let mut data = request();
    data["view"]["time_range"] = json!("everything");
    decline(Code::Invalid, current(), data);
    let mut data = request();
    data["version"] = json!(2);
    decline(Code::Unsupported, current(), data);
    let mut data = request();
    data["ttl_ms"] = json!(3001);
    decline(Code::Invalid, current(), data);
    let mut data = request();
    data["target"]
        .as_object_mut()
        .unwrap()
        .remove("host_process_id");
    decline(Code::Invalid, current(), data);
}
#[test]
fn boundaries_and_early_blocks_are_independent() {
    let mut now = current();
    now.clock.wall_ms = 13_000;
    decline(Code::Expired, now, request());
    let mut now = current();
    now.clock.wall_ms = 9_999;
    decline(Code::Invalid, now, request());
    let mut now = current();
    now.clock.mono_ms = 1_009;
    now.user_touch_mono_ms = Some(10);
    decline(Code::BusyUser, now, request());
    let mut now = current();
    now.clock.mono_ms = 1_010;
    now.user_touch_mono_ms = Some(10);
    assert!(matches!(
        read(&mut State::default(), &now, request(), 11),
        Decision::Apply(_)
    ));
    let mut now = current();
    now.editor_generation = None;
    decline(Code::Closed, now, request());
    let n = [
        (Code::BusyRecord, 1),
        (Code::BusyListen, 2),
        (Code::BusyBlind, 3),
        (Code::BusyOffline, 4),
        (Code::BusyRestore, 5),
    ];
    for (code, index) in n {
        let mut now = current();
        match index {
            1 => now.conditions.record = true,
            2 => now.conditions.listen = true,
            3 => now.conditions.blind = true,
            4 => now.conditions.offline = true,
            _ => now.conditions.restoring = true,
        }
        decline(code, now, request());
    }
}
#[test]
fn last_moment_guard_and_missing_observation_no_applied() {
    let mut state = State::default();
    let mut now = current();
    assert!(matches!(
        read(&mut state, &now, request(), 1),
        Decision::Apply(_)
    ));
    now.conditions.blind = true;
    assert!(state.take_action(ID, &now, 2).is_none());
    assert_eq!(state.acks().next().unwrap().code, Code::BusyBlind);
    let mut state = State::default();
    now.conditions.blind = false;
    assert!(matches!(
        read(&mut state, &now, request(), 1),
        Decision::Apply(_)
    ));
    let action = state.take_action(ID, &now, 2).unwrap();
    now.editor_generation = Some(8);
    assert!(state.finish(action, &now, None, 3).is_none());
    assert!(state.acks().next().is_none());
}
#[test]
fn additive_registry_entry_and_bounded_replay_memory() {
    fn sample(_: &serde_json::Map<String, Value>) -> Option<Page> {
        Some(Page {
            domain: "frequency".into(),
            page: "spectrum".into(),
            target: "absolute".into(),
            time_range: None,
        })
    }
    let mut data = request();
    data["kind"] = json!("synthetic/1");
    let data = serde_json::to_vec(&data).unwrap();
    let entries = [REGISTRATION, ("synthetic/1", sample as KindDecoder)];
    assert!(matches!(
        State::default().receive(&current(), Some(VerifiedBytes(&data)), &entries, 1),
        Decision::Apply(_)
    ));
    let mut state = State::default();
    let now = current();
    for i in 1..=100 {
        let mut value = request();
        value["kind"] = json!("unsupported/1");
        value["request_id"] = json!(format!("00000000-0000-4000-8000-{i:012}"));
        assert!(matches!(
            read(&mut state, &now, value, i),
            Decision::Decline(Code::Unsupported)
        ));
    }
    assert_eq!(state.recent.len(), 32);
    assert_eq!(
        state.acks().map(|a| a.seq).collect::<Vec<_>>(),
        [97, 98, 99, 100]
    );
}

#[test]
fn action_from_superseded_identity_or_clock_never_reports_success() {
    let mut state = State::default();
    let mut now = current();
    let Decision::Apply(plan) = read(&mut state, &now, request(), 1) else {
        panic!("prepare");
    };
    let action = state.take_action(ID, &now, 2).unwrap();
    let before = now.visible_page.replace(plan.page().clone()).unwrap();
    let prior = now.target.clone();
    now.target.watch_owner_id = "32345678-1234-4321-8000-000000000001".into();
    let seen = Observation {
        target: prior,
        editor_generation: 7,
        old: before,
        new: plan.page().clone(),
    };
    assert!(state.finish(action, &now, Some(seen), 3).is_none());
    assert!(state.acks().next().is_none());

    let mut state = State::default();
    let mut now = current();
    let Decision::Apply(plan) = read(&mut state, &now, request(), 1) else {
        panic!("prepare");
    };
    let action = state.take_action(ID, &now, 2).unwrap();
    let before = now.visible_page.replace(plan.page().clone()).unwrap();
    let seen = Observation {
        target: now.target.clone(),
        editor_generation: 7,
        old: before,
        new: plan.page().clone(),
    };
    now.clock.wall_ms -= 1;
    assert!(state.finish(action, &now, Some(seen), 3).is_none());
    assert!(state.acks().next().is_none());
}

#[test]
fn existing_page_needs_guarded_confirmation_but_no_redraw_or_new_cause() {
    let mut now = current();
    let mut state = State::default();
    let mut value = request();
    value["view"] =
        json!({"domain":"level","page":"summary","target":"absolute","time_range":null});
    assert!(matches!(
        read(&mut state, &now, value.clone(), 11),
        Decision::Apply(_)
    ));
    assert!(state.acks().next().is_none());
    let action = state
        .take_action(ID, &now, 12)
        .expect("guarded confirmation");
    assert_eq!(now.visible_page.as_ref(), Some(action.page()));
    assert!(state.confirm_current(action, &now));
    assert_eq!(state.acks().next().unwrap().seq, 5);
    assert_eq!(state.acks().next().unwrap().code, Code::Applied);
    assert!(state.take_action(ID, &now, 12).is_none());
    assert!(matches!(
        read(&mut state, &now, value.clone(), 12),
        Decision::Silent
    ));
    now.visible_page_seq = None;
    let mut unavailable = State::default();
    assert!(matches!(
        read(&mut unavailable, &now, value, 13),
        Decision::Apply(_)
    ));
    let action = unavailable
        .take_action(ID, &now, 14)
        .expect("guarded confirmation");
    assert!(!unavailable.confirm_current(action, &now));
    assert_eq!(unavailable.acks().count(), 0);
}

#[test]
fn only_an_interleaved_recent_id_with_no_retained_ack_gets_one_duplicate_ack() {
    let mut state = State::default();
    let now = current();
    let numbered = |i: u64| {
        let mut v = request();
        v["request_id"] = json!(format!("00000000-0000-4000-8000-{i:012}"));
        v["kind"] = json!("unsupported/1");
        v
    };
    assert!(matches!(
        read(&mut state, &now, numbered(1), 1),
        Decision::Decline(Code::Unsupported)
    ));
    assert!(matches!(
        read(&mut state, &now, numbered(2), 2),
        Decision::Decline(Code::Unsupported)
    ));
    assert!(matches!(
        read(&mut state, &now, numbered(1), 3),
        Decision::Silent
    ));
    assert_eq!(state.acks().count(), 2);
    for i in 3..=6 {
        let _ = read(&mut state, &now, numbered(i), i + 1);
    }
    assert!(matches!(
        read(&mut state, &now, numbered(1), 8),
        Decision::Decline(Code::Duplicate)
    ));
    assert_eq!(state.acks().last().unwrap().code, Code::Duplicate);
    assert_eq!(state.acks().last().unwrap().seq, 8);
    for i in 7..=10 {
        let _ = read(&mut state, &now, numbered(i), i + 2);
    }
    assert!(matches!(
        read(&mut state, &now, numbered(1), 20),
        Decision::Silent
    ));
    assert_eq!(state.acks().last().unwrap().seq, 12);
}

#[test]
fn shared_reverse_link_examples_match_this_pure_policy() {
    let cases: Value = serde_json::from_str(include_str!("contract-examples.json")).unwrap();
    let overlay: Value =
        serde_json::from_str(include_str!("0455-expectation-overlay.json")).unwrap();
    let mut checked = 0;
    for source in cases["cases"].as_array().unwrap() {
        let name = source["case"].as_str().unwrap();
        // The final pair is for the Kirin ACK consumer, not this Hypha policy.
        if name == "26-old-ack-current-target-mismatch" {
            assert_eq!(source["expected"]["consumer_success"], false);
            assert_eq!(source["expected"]["new_request_emitted"], false);
            continue;
        }
        let mut ctx = source["context"].clone();
        let mut expected = source["expected"].clone();
        let changes = &overlay["case_overrides"][name];
        for (key, value) in changes["context"].as_object().into_iter().flatten() {
            ctx[key] = value.clone();
        }
        for (key, value) in changes["expected"].as_object().into_iter().flatten() {
            expected[key] = value.clone();
        }

        let mut now = current();
        now.target = serde_json::from_value(ctx["target"].clone()).unwrap();
        now.clock = Clock {
            wall_ms: ctx["wall_ms"].as_u64().unwrap(),
            mono_ms: ctx["mono_ms"].as_u64().unwrap(),
        };
        now.deadline_wall_ms = now.clock.wall_ms;
        now.editor_generation = ctx["editor_generation"].as_u64();
        now.visible_page = serde_json::from_value(ctx["visible_page"].clone()).unwrap();
        now.visible_page_seq = ctx["visible_page_seq"].as_u64();
        now.user_touch_mono_ms = ctx["user_touch_mono_ms"].as_u64();
        let flag = |key: &str| ctx[key].as_bool().unwrap_or(false);
        now.conditions = Conditions {
            enabled: flag("enabled"),
            record: flag("record"),
            listen: flag("listen"),
            blind: flag("blind"),
            offline: flag("offline"),
            restoring: flag("restoring"),
        };

        let mut state = State::default();
        let id = source["request"]["request_id"].as_str().unwrap();
        let input = source["request"].clone();
        let mut actions = 0;
        let mut cause = None;
        let decision = if !now.permits_read() || ctx["owner_proof"] != "synthetic-pass" {
            state.receive(&now, None, &[REGISTRATION], 11)
        } else if let Some(length) = ctx["byte_length"].as_u64() {
            assert_eq!(length, 4097);
            state.receive(&now, Some(VerifiedBytes(&[0; 4097])), &[REGISTRATION], 11)
        } else {
            read(&mut state, &now, input.clone(), 11)
        };
        if let Decision::Apply(_) = decision {
            let action = state.take_action(id, &now, 11).expect(name);
            if now.visible_page.as_ref() == Some(action.page()) {
                // A guarded confirmation is not a page setter. Keep the
                // JSON contract and its externally visible ACK unchanged.
                assert_eq!(expected["decision"], "already_current", "{name}");
                assert_eq!(
                    state.confirm_current(action, &now),
                    now.visible_page_seq.is_some(),
                    "{name}"
                );
            } else {
                actions += 1;
                let observation = if name == "02-no-observed-transition" {
                    None
                } else {
                    let new = action.page().clone();
                    let old = now.visible_page.replace(new.clone()).unwrap();
                    Some(Observation {
                        target: now.target.clone(),
                        editor_generation: now.editor_generation.unwrap(),
                        old,
                        new,
                    })
                };
                cause = state.finish(action, &now, observation, 11);
            }
            assert!(state.take_action(id, &now, 12).is_none(), "{name}");
        }
        if name == "08-exact-replay" {
            assert_eq!(expected["replay_decision"], "silent");
            assert!(
                matches!(read(&mut state, &now, input, 12), Decision::Silent),
                "{name}"
            );
        }
        assert_eq!(
            serde_json::to_value(state.acks().collect::<Vec<_>>()).unwrap(),
            expected["link_ack"],
            "{name}"
        );
        assert_eq!(json!(cause), expected["view_cause"], "{name}");
        assert_eq!(
            json!(actions),
            expected["logical_page_action_calls"],
            "{name}"
        );
        checked += 1;
    }
    assert_eq!(checked, 24);
}
