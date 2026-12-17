use super::*;
use serde_json::{json, Value};
use std::{fs, os::unix::fs::PermissionsExt};

const OWNER: &str = "40100102-1234-4abc-8def-123456789001";
const REQUEST: &str = "00000000-0000-4000-8000-000000000101";

fn verify_roundtrip(session: &str, request_session: &str, applied: bool) {
    let temp = tempfile::tempdir().unwrap();
    let watch_path = temp.path().join("post.json");
    let request_path = temp.path().join("link_request.fixture_instance.json");
    let opened = unix_ms(SystemTime::now()).unwrap() - 5000;
    let pid = crate::current_host_process_id();
    let legacy = json!({"v":2,"role":"POST","instance_id":"fixture_instance",
        "daw_session_id":session,"host_process_id":pid,"watch_owner_id":OWNER})
    .to_string();
    let metadata = Arc::new(WatchMetadata::default());
    let display = LocalWatchDisplay::new(None, Arc::clone(&metadata), 2);
    let level = WatchView::from_codes(1, 1, 1, 0).unwrap();
    let time = WatchView::from_codes(2, 3, 1, 1).unwrap();
    let active = {
        let mut reverse = metadata.reverse.lock().unwrap();
        reverse.bind_window_at(11, opened, || {
            Some(request::Clock {
                wall_ms: opened,
                mono_ms: 0,
            })
        });
        reverse.transition_opt_in(true, reverse::fixture_activation_clock)
    };
    assert!(active);
    metadata.reverse_enabled.store(active, Ordering::Release);
    metadata.set_link_window(Some(opened), None, Some(level), Cause::Host, false);

    let publish = || {
        serde_json::from_str::<Value>(&display.extend(
            legacy.clone(),
            SignalState::Inactive,
            &watch_path,
            OWNER,
        ))
        .unwrap()
    };
    assert_eq!(publish()["link"]["accepts"], json!([]));
    assert_eq!(metadata.request_probe_count.load(Ordering::Relaxed), 0);
    extern "C" fn fixture_permission() -> u8 {
        std::panic::catch_unwind(|| 1).unwrap_or(0)
    }
    metadata.bind_shared_reverse_permission(fixture_permission);
    fs::write(
        &request_path,
        json!({"version":1,"request_id":REQUEST,"kind":"view/1",
            "target":{"instance_id":"fixture_instance","daw_session_id":request_session,
                "host_process_id":pid,"watch_owner_id":OWNER},
            "issuer":{"product":"kirin-os","device":"synthetic","epoch":"test"},
            "issued_at_ms":unix_ms(SystemTime::now()).unwrap(),"ttl_ms":3000,
            "view":{"domain":"time","page":"history","target":"absolute","time_range":"30s"}})
        .to_string(),
    )
    .unwrap();
    fs::set_permissions(&request_path, fs::Permissions::from_mode(0o600)).unwrap();
    let observed = publish();

    assert_eq!(observed["daw_session_id"], json!(session));
    assert_eq!(
        observed["link"]["accepts"],
        json!(["view/1"]),
        "an otherwise eligible Watch tuple with a literal empty session admits the owned reader"
    );
    permission::assert_one_reader_entry(&metadata);
    if applied {
        let action = metadata.take_reverse_request(11, false).unwrap();
        assert_eq!(action.coordinates, [2, 3, 1, 1]);
        assert!(metadata.finish_reverse_request(11, action.ticket, opened, 0, time, false));
        metadata.set_link_window(Some(opened), None, Some(time), Cause::Host, false);
        let wire = publish();
        assert_eq!(wire["view"]["cause"], format!("request:{REQUEST}"));
        assert_eq!(
            wire["link"]["ack"],
            json!([{"request_id":REQUEST,"code":"applied","seq":wire["view"]["seq"]}])
        );
    } else {
        assert!(metadata.take_reverse_request(11, false).is_none());
        assert_eq!(observed["view"]["cause"], "host");
        assert!(observed["link"]["ack"]
            .as_array()
            .unwrap()
            .iter()
            .any(|ack| ack["request_id"] == REQUEST && ack["code"] == "not_target"));
    }
}

#[test]
fn watch_explicit_empty_session_uses_exact_tuple_and_ack() {
    verify_roundtrip("", "", true);
    verify_roundtrip("", "fixture_session", false);
    verify_roundtrip("fixture_session", "", false);
}
