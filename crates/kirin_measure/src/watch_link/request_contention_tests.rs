//! Deterministic Watch writer integration tests using only private, generated fixtures.
use super::*;
use serde_json::{json, Value};
use std::{fs, os::unix::fs::PermissionsExt, sync::mpsc::sync_channel};

const OWNER: &str = "40100102-1234-4abc-8def-123456789001";
const ID: &str = "00000000-0000-4000-8000-000000000501";
const WINDOW: u64 = 11;

struct Fixture {
    _root: tempfile::TempDir,
    watch_path: std::path::PathBuf,
    request_path: std::path::PathBuf,
    metadata: Arc<WatchMetadata>,
    display: LocalWatchDisplay,
    legacy: String,
    opened: u64,
}

impl Fixture {
    fn new() -> Self {
        extern "C" fn explicit_on() -> u8 {
            std::panic::catch_unwind(|| 1).unwrap_or(0)
        }
        Self::with_shared_permission(explicit_on)
    }

    fn with_shared_permission(check: extern "C" fn() -> u8) -> Self {
        let root = tempfile::tempdir().unwrap();
        let watch_path = root.path().join("synthetic-watch.json");
        let request_path = root.path().join("link_request.fixture_instance.json");
        let metadata = Arc::new(WatchMetadata::default());
        metadata.bind_shared_reverse_permission(check);
        let display = LocalWatchDisplay::new(None, Arc::clone(&metadata), 2);
        let activated = super::reverse::fixture_activation_clock().unwrap();
        let now = activated.wall_ms + 1;
        let opened = now - 5000;
        metadata
            .reverse
            .lock()
            .unwrap()
            .bind_window_at(WINDOW, opened, || {
                Some(super::request::Clock {
                    wall_ms: opened,
                    mono_ms: 0,
                })
            });
        metadata.set_link_window(
            Some(opened),
            None,
            WatchView::from_codes(1, 1, 1, 0),
            Cause::Host,
            false,
        );
        let owner = json!({"instance_id":"fixture_instance","daw_session_id":"fixture_session",
            "host_process_id":crate::current_host_process_id(),"watch_owner_id":OWNER});
        let mut legacy = owner.clone();
        legacy["v"] = json!(2);
        let this = Self {
            _root: root,
            watch_path,
            request_path,
            metadata,
            display,
            legacy: legacy.to_string(),
            opened,
        };
        assert_eq!(this.publish()["link"]["accepts"], json!([]));
        let active = this
            .metadata
            .reverse
            .lock()
            .unwrap()
            .transition_opt_in(true, || Some(activated));
        assert!(active);
        this.metadata
            .reverse_enabled
            .store(active, Ordering::Release);
        this.request_time_history(ID, now);
        let ready = this.publish(); // The ordinary Watch writer has accepted the exact pending change.
        assert_eq!(ready["link"]["accepts"], json!(["view/1"]));
        assert_eq!(ready["link"]["ack"], json!([]));
        assert_eq!(ready["view"]["page"], "summary");
        this
    }

    fn request_time_history(&self, id: &str, now: u64) {
        let mut target: Value = serde_json::from_str(&self.legacy).unwrap();
        target.as_object_mut().unwrap().remove("v");
        fs::write(
            &self.request_path,
            json!({"version":1,"request_id":id,"kind":"view/1","target":target,
            "issuer":{"product":"kirin-os","device":"synthetic","epoch":"test"},
            "issued_at_ms":now,"ttl_ms":3000,
            "view":{"domain":"time","page":"history","target":"absolute","time_range":"30s"}})
            .to_string(),
        )
        .unwrap();
        fs::set_permissions(&self.request_path, fs::Permissions::from_mode(0o600)).unwrap();
    }

    fn publish(&self) -> Value {
        self.publish_as(&self.legacy)
    }

    fn publish_as(&self, legacy: &str) -> Value {
        serde_json::from_str(&self.display.extend(
            legacy.to_owned(),
            SignalState::Inactive,
            &self.watch_path,
            OWNER,
        ))
        .unwrap()
    }

    fn with_metadata_busy(&self, one_tick: impl FnOnce() -> Value) -> Value {
        std::thread::scope(|scope| {
            let (notify_locked, wait_locked) = sync_channel(0);
            let (notify_done, wait_done) = sync_channel(0);
            let metadata = &self.metadata;
            scope.spawn(move || {
                let _guard = metadata.inner.lock().unwrap();
                notify_locked.send(()).unwrap();
                let _ = wait_done.recv();
            });
            wait_locked.recv().unwrap();
            let wire = one_tick();
            notify_done.send(()).unwrap();
            wire
        })
    }

    fn take(&self) -> WatchRequest {
        self.metadata
            .take_reverse_request(WINDOW, false)
            .expect("the exact queued receipt survives a transient busy writer")
    }
}

fn verify_once(take_before_busy: bool) {
    let rig = Fixture::new();
    let taken = take_before_busy.then(|| rig.take());
    let delayed = rig.with_metadata_busy(|| rig.publish());
    let restored = rig.publish();
    let receipt = taken.unwrap_or_else(|| rig.take());
    assert_eq!(receipt.coordinates, [2, 3, 1, 1]);
    let wanted = WatchView::from_codes(2, 3, 1, 1).unwrap();
    assert!(
        rig.metadata
            .finish_reverse_request(WINDOW, receipt.ticket, rig.opened, 0, wanted, false),
        "the original taken receipt survives a transient busy writer"
    );
    let committed = rig.publish();
    assert_eq!(delayed["link"]["accepts"], json!(["view/1"]));
    assert_eq!(delayed["link"]["ack"], json!([]));
    assert_eq!(restored["view"]["page"], "summary");
    assert_eq!(committed["view"]["cause"], format!("request:{ID}"));
    assert_eq!(
        committed["link"]["ack"],
        json!([{"request_id":ID,"code":"applied","seq":committed["view"]["seq"]}])
    );
    assert!(rig.metadata.take_reverse_request(WINDOW, false).is_none());
    assert!(!rig.metadata.finish_reverse_request(
        WINDOW,
        receipt.ticket,
        rig.opened,
        0,
        wanted,
        false
    ));
    assert_eq!(rig.publish()["view"], committed["view"]);
}

#[test]
fn watch_writer_keeps_queued_request_through_one_busy_metadata_tick() {
    verify_once(false);
}

#[test]
fn watch_writer_keeps_taken_request_through_one_busy_metadata_tick() {
    verify_once(true);
}

#[test]
fn watch_writer_does_not_keep_offer_for_a_confirmed_invalid_owner() {
    let rig = Fixture::new();
    let other = json!({"v":2,"instance_id":"fixture_instance","daw_session_id":"fixture_session",
        "host_process_id":crate::current_host_process_id(),"watch_owner_id":"40100102-1234-4abc-8def-123456789002"});
    let invalid = rig.with_metadata_busy(|| rig.publish_as(&other.to_string()));
    assert_eq!(invalid["link"]["accepts"], json!([]));
    assert_eq!(invalid["link"]["ack"], json!([]));
    rig.publish();
    assert!(rig.metadata.take_reverse_request(WINDOW, false).is_none());
}

#[test]
fn watch_writer_does_not_reuse_offer_under_the_same_lease_in_a_different_session() {
    let rig = Fixture::new();
    let mut other: Value = serde_json::from_str(&rig.legacy).unwrap();
    other["daw_session_id"] = json!("a_different_fixture_session");
    let invalid = rig.with_metadata_busy(|| rig.publish_as(&other.to_string()));
    assert_eq!(invalid["link"]["accepts"], json!([]));
    assert_eq!(invalid["link"]["ack"], json!([]));
    rig.publish();
    assert!(rig.metadata.take_reverse_request(WINDOW, false).is_none());
}

#[test]
fn watch_writer_turns_off_even_when_a_formerly_confirmed_owner_is_busy() {
    let rig = Fixture::new();
    rig.metadata.set_reverse_accepts(false);
    let off = rig.with_metadata_busy(|| rig.publish());
    assert_eq!(off["link"]["accepts"], json!([]));
    assert_eq!(off["link"]["ack"], json!([]));
    assert!(rig.metadata.take_reverse_request(WINDOW, false).is_none());
}

#[test]
fn watch_writer_keeps_confirmed_view_and_same_page_receipts_through_metadata_contention() {
    let rig = Fixture::new();
    let receipt = rig.take();
    let wanted = WatchView::from_codes(2, 3, 1, 1).unwrap();
    assert!(rig.metadata.finish_reverse_request(
        WINDOW,
        receipt.ticket,
        rig.opened,
        0,
        wanted,
        false
    ));
    let first = rig.publish();
    let old_seq = &first["view"]["seq"];
    assert_ne!(*old_seq, Value::Null);
    assert_eq!(first["view"]["cause"], format!("request:{ID}"));
    assert_eq!(
        first["link"]["ack"],
        json!([{"request_id":ID,"code":"applied","seq":old_seq}])
    );

    let busy = rig.with_metadata_busy(|| rig.publish());
    let again = "00000000-0000-4000-8000-000000000502";
    rig.request_time_history(again, unix_ms(SystemTime::now()).unwrap());
    let waiting = rig.publish();
    assert_eq!(
        waiting["view"], first["view"],
        "a transient writer tick must not renumber an unchanged, confirmed page"
    );
    assert_eq!(
        busy["view"], first["view"],
        "confirmed page and its origin remain visible during harmless metadata contention"
    );
    assert_eq!(busy["link"]["ack"], first["link"]["ack"]);
    assert_eq!(waiting["link"]["ack"], first["link"]["ack"]);
    // A second same-page receipt still needs the ordinary current editor confirmation.
    let same_page = rig.take();
    assert_eq!(same_page.coordinates, receipt.coordinates);
    assert!(rig.metadata.reject_reverse_request(
        WINDOW,
        same_page.ticket,
        request::Code::Applied as u8,
        false
    ));
    let second = rig.publish();
    assert_eq!(second["view"], first["view"]);
    assert_eq!(
        second["link"]["ack"],
        json!([
            {"request_id":ID,"code":"applied","seq":old_seq},
            {"request_id":again,"code":"applied","seq":old_seq}
        ])
    );
    assert!(rig.metadata.take_reverse_request(WINDOW, false).is_none());
}

fn published_time(rig: &Fixture) -> Value {
    let receipt = rig.take();
    let selected = WatchView::from_codes(2, 3, 1, 1).unwrap();
    assert!(rig.metadata.finish_reverse_request(
        WINDOW,
        receipt.ticket,
        rig.opened,
        0,
        selected,
        false
    ));
    let wire = rig.publish();
    assert_eq!(wire["view"]["cause"], format!("request:{ID}"));
    assert_ne!(wire["view"]["seq"], Value::Null);
    wire
}

#[test]
fn watch_writer_withholds_receipts_when_reverse_authority_is_busy_without_renumbering() {
    let rig = Fixture::new();
    let first = published_time(&rig);
    let busy = {
        let _reverse = rig.metadata.reverse.lock().unwrap();
        rig.publish()
    };
    assert!(busy["view"].is_null());
    assert_eq!(busy["link"]["ack"], json!([]));
    assert_eq!(busy["link"]["accepts"], json!([]));
    assert_eq!(rig.publish()["view"], first["view"]);
}

#[test]
fn watch_writer_does_not_publish_an_older_view_during_a_local_edit() {
    let rig = Fixture::new();
    let first = published_time(&rig);
    let busy = {
        let _edit = rig.metadata.local_view_edits.begin();
        rig.with_metadata_busy(|| rig.publish())
    };
    assert!(busy["view"].is_null());
    assert_eq!(busy["link"]["ack"], json!([]));
    assert_eq!(busy["link"]["accepts"], json!([]));
    assert_eq!(rig.publish()["view"], first["view"]);
}

#[test]
fn watch_writer_preserves_revocation_precedence_over_busy_projection() {
    for protect in ["off", "blind", "window"] {
        let rig = Fixture::new();
        published_time(&rig);
        match protect {
            "off" => rig.metadata.set_reverse_accepts(false),
            "blind" => rig.metadata.blind_barrier.store(true, Ordering::Release),
            "window" => rig.metadata.bind_reverse_window(WINDOW + 1, rig.opened + 1),
            _ => unreachable!(),
        }
        let guarded = rig.with_metadata_busy(|| rig.publish());
        assert!(guarded["view"].is_null(), "{protect}");
        assert_eq!(guarded["link"]["ack"], json!([]), "{protect}");
        assert_eq!(guarded["link"]["accepts"], json!([]), "{protect}");
        assert!(rig.metadata.take_reverse_request(WINDOW, false).is_none());
    }
}

#[test]
fn watch_writer_does_not_republish_confirmed_projection_without_fresh_shared_consent() {
    use std::sync::atomic::AtomicU8;
    static CONSENT: AtomicU8 = AtomicU8::new(1);
    extern "C" fn read_fixture_consent() -> u8 {
        std::panic::catch_unwind(|| CONSENT.load(Ordering::Relaxed)).unwrap_or(0)
    }
    let rig = Fixture::with_shared_permission(read_fixture_consent);
    published_time(&rig);
    let probes = rig.metadata.request_probe_count.load(Ordering::Relaxed);
    let reads = rig.metadata.request_reader_count.load(Ordering::Relaxed);
    // The local copy still says ON, but the normal shared callback no longer confirms it.
    CONSENT.store(2, Ordering::Relaxed);
    let unconfirmed = rig.with_metadata_busy(|| rig.publish());
    assert!(unconfirmed["view"].is_null());
    assert_eq!(unconfirmed["link"]["ack"], json!([]));
    assert_eq!(unconfirmed["link"]["accepts"], json!([]));
    assert_eq!(
        rig.metadata.request_probe_count.load(Ordering::Relaxed),
        probes
    );
    assert_eq!(
        rig.metadata.request_reader_count.load(Ordering::Relaxed),
        reads
    );
}
