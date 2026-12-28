use super::*;
use crate::plugin_data::{Frame, PsbSnapshot, Role};
use std::fs;
use std::io;

fn data(role: Role) -> PluginDataFile {
    PluginDataFile::new(
        "synthetic-installation".into(),
        "synthetic-project".into(),
        "synthetic-instance".into(),
        role,
        None,
        48_000,
        None,
        None,
        None,
        None,
    )
}

fn assert_original_bytes(mut data: PluginDataFile) {
    let mut canonical = data.clone();
    canonical.checksum = compute_checksum(&canonical).unwrap();
    let expected = serde_json::to_vec(&canonical).unwrap();
    assert_eq!(
        serde_json::to_string(&canonical).unwrap().as_bytes(),
        expected
    );
    let encoded = encode_with_checksum(&mut data).unwrap();
    assert_eq!(encoded, expected);
    assert_eq!(data.checksum, canonical.checksum);
    assert!(super::super::verify_checksum(&data));
    assert_eq!(data.checksum.len(), 64);
}

#[test]
fn single_serialization_preserves_canonical_bytes_and_escaped_optional_text() {
    assert_original_bytes(data(Role::Pre));
    let mut record = data(Role::Post);
    record.chain_memo = "菌糸🙂 \"checksum\":\"\"} \\ \n\u{0}".into();
    record.bus = Some("MID / SIDE".into());
    record.pair_name = Some("前後 \"checksum\":\"quoted\"".into());
    record.pair_pre_name = Some(String::new());
    record.record_session_id = Some("synthetic-record".into());
    record.capture_generation_id = Some("synthetic-generation".into());
    record.commit_status = Some("pair_pending".into());
    record.integrity_reasons = vec!["嵌入 } \"checksum\":\"\"".into()];
    record.lufs_i = Some(-14.3);
    record.lra = Some(8.7);
    record.plr = Some(13.1);
    record.checksum = "previous checksum containing \"checksum\":\"\"}".into();
    assert_original_bytes(record);
}

#[test]
fn single_serialization_preserves_large_native_trace_and_psb_payloads() {
    let mut record = data(Role::Post);
    for index in 0..36_000 {
        record.frames.push(Frame {
            t_ms: index * 100,
            n_prime: Some(std::array::from_fn(|band| 0.01 * (band + 1) as f64)),
            n_prime_total: Some(7.1),
            sharpness: Some(1.4),
            lufs_m: -14.3,
            true_peak: -1.2,
            crest: 12.6,
            psr: (index >= 30).then_some(13.1),
        });
    }
    record.psb_snapshots = Some(
        (0..7_200)
            .map(|index| PsbSnapshot {
                t_ms: index * 500,
                psb: std::array::from_fn(|band| -45.0 + band as f64),
                interpolatable: true,
            })
            .collect(),
    );
    record.trace_slot_positions = (0..36_000).map(|index| index * 4_800).collect();
    assert_original_bytes(record);
}

#[test]
fn failed_serialization_and_unwinding_restore_the_previous_checksum() {
    let mut record = data(Role::Post);
    record.checksum = "confirmed old value".into();
    let error = encode_using(
        &mut record,
        |value| {
            assert!(value.checksum.is_empty());
            Err(serde_json::Error::io(io::Error::other(
                "injected serialization failure",
            )))
        },
        serde_json::to_vec,
    );
    assert!(error.is_err());
    assert_eq!(record.checksum, "confirmed old value");
    let panic = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let _ = encode_using(
            &mut record,
            |_| panic!("injected serializer panic"),
            serde_json::to_vec,
        );
    }));
    assert!(panic.is_err());
    assert_eq!(record.checksum, "confirmed old value");
}

#[test]
fn unsupported_final_shape_uses_the_canonical_fallback() {
    let mut record = data(Role::Post);
    record.chain_memo = "nested \"checksum\":\"\"}".into();
    let bytes = encode_using(
        &mut record,
        |_| Ok(br#"{"checksum":"","future":"field after checksum"}"#.to_vec()),
        serde_json::to_vec,
    )
    .unwrap();
    assert_eq!(bytes, serde_json::to_vec(&record).unwrap());
    assert_eq!(record.checksum, compute_checksum(&record).unwrap());
    assert!(super::super::verify_checksum(&record));
}

#[test]
fn failed_fallback_serialization_restores_the_previous_checksum() {
    let mut record = data(Role::Post);
    record.checksum = "previous confirmed checksum".into();
    let encoded = encode_using(
        &mut record,
        |_| Ok(br#"{"checksum":"","future":"field after checksum"}"#.to_vec()),
        |value| {
            assert_eq!(value.checksum, compute_checksum(value).unwrap());
            Err(serde_json::Error::io(io::Error::other(
                "injected final serialization failure",
            )))
        },
    );
    assert!(encoded.is_err());
    assert_eq!(record.checksum, "previous confirmed checksum");
}

#[test]
fn failed_atomic_write_preserves_the_existing_target_and_checksum_contract() {
    let temporary = tempfile::tempdir().unwrap();
    let destination = temporary.path().join("confirmed.json");
    fs::write(&destination, b"previous confirmed bytes").unwrap();
    let invalid_tmp = temporary.path().join("blocked.tmp");
    fs::create_dir(&invalid_tmp).unwrap();
    let paths = super::super::WriterPaths::build(
        temporary.path(),
        "synthetic-project",
        "synthetic-instance",
        Role::Post,
        "2026-10-08T00:00:00Z",
    );
    let mut writer = PluginDataWriter {
        paths,
        data: data(Role::Post),
    };
    assert!(writer
        .write_atomic_with_tmp(destination.clone(), invalid_tmp)
        .is_err());
    assert_eq!(fs::read(destination).unwrap(), b"previous confirmed bytes");
    assert!(super::super::verify_checksum(writer.data()));
}

#[test]
fn failed_atomic_rename_keeps_the_destination_and_complete_temporary_bytes() {
    let temporary = tempfile::tempdir().unwrap();
    let destination = temporary.path().join("destination-directory");
    fs::create_dir(&destination).unwrap();
    fs::write(destination.join("canary"), b"untouched").unwrap();
    let tmp = temporary.path().join("complete.tmp");
    let paths = super::super::WriterPaths::build(
        temporary.path(),
        "synthetic-project",
        "synthetic-instance",
        Role::Post,
        "2026-10-08T00:00:00Z",
    );
    let mut writer = PluginDataWriter {
        paths,
        data: data(Role::Post),
    };
    assert!(writer
        .write_atomic_with_tmp(destination.clone(), tmp.clone())
        .is_err());
    assert_eq!(fs::read(destination.join("canary")).unwrap(), b"untouched");
    assert_eq!(
        fs::read(tmp).unwrap(),
        serde_json::to_vec(writer.data()).unwrap()
    );
    assert!(super::super::verify_checksum(writer.data()));
}

#[test]
fn record_save_syncs_bytes_before_the_rename_and_a_failed_sync_still_saves() {
    for fail in [false, true] {
        let temporary = tempfile::tempdir().unwrap();
        let destination = temporary.path().join("take.json");
        let tmp = temporary.path().join("take.json.tmp");
        let paths = super::super::WriterPaths::build(
            temporary.path(),
            "synthetic-project",
            "synthetic-instance",
            Role::Pre,
            "2026-10-08T00:00:00Z",
        );
        let mut writer = PluginDataWriter {
            paths,
            data: data(Role::Pre),
        };
        let syncs = crate::atomic_file::durable::test_hook::syncs_during(fail, || {
            writer
                .write_atomic_with_tmp(destination.clone(), tmp.clone())
                .unwrap();
        });
        assert_eq!(syncs.first(), Some(&("file", tmp.clone())));
        assert_eq!(syncs.len(), if cfg!(unix) { 2 } else { 1 });
        let saved: PluginDataFile =
            serde_json::from_slice(&fs::read(&destination).unwrap()).unwrap();
        assert!(super::super::verify_checksum(&saved));
        assert!(!tmp.exists());
    }
}

#[test]
fn pair_record_files_take_the_durable_atomic_write() {
    let temporary = tempfile::tempdir().unwrap();
    let member = temporary.path().join("member.json");
    let mut record = data(Role::Post);
    let syncs = crate::atomic_file::durable::test_hook::syncs_during(true, || {
        write_plugin_data_atomic(&member, &mut record).unwrap();
    });
    assert_eq!(syncs.iter().filter(|(kind, _)| *kind == "file").count(), 1);
    let saved: PluginDataFile = serde_json::from_slice(&fs::read(&member).unwrap()).unwrap();
    assert!(super::super::verify_checksum(&saved));
}

#[test]
fn a_first_pair_commit_makes_its_new_directories_durable() {
    let temporary = tempfile::tempdir().unwrap();
    let sessions = temporary.path().join("record_sessions");
    let member = sessions.join("session").join("member.json");
    let mut record = data(Role::Pre);
    let syncs = crate::atomic_file::durable::test_hook::syncs_during(false, || {
        write_plugin_data_atomic(&member, &mut record).unwrap();
    });
    let directories: Vec<_> = syncs
        .iter()
        .filter(|(kind, _)| *kind == "directory")
        .map(|(_, path)| path.clone())
        .collect();
    let expected = if cfg!(unix) {
        vec![
            temporary.path().to_path_buf(),
            sessions.clone(),
            sessions.join("session"),
        ]
    } else {
        Vec::new()
    };
    assert!(directories.ends_with(&expected), "{directories:?}");
    assert!(member.is_file());
}

#[cfg(unix)]
#[test]
fn durable_record_save_rejects_a_parent_outside_its_configured_test_root() {
    let fixture = tempfile::tempdir().unwrap();
    let root = fixture.path().join("record-root");
    let separate = fixture.path().join("separate-fixture");
    fs::create_dir(&root).unwrap();
    fs::create_dir(&separate).unwrap();
    let paths = super::super::WriterPaths::build(
        &root,
        "synthetic-project",
        "synthetic-instance",
        Role::Post,
        "2026-10-08T00:00:00Z",
    );
    let parent = paths.final_path.parent().unwrap();
    fs::create_dir_all(parent.parent().unwrap()).unwrap();
    std::os::unix::fs::symlink(&separate, parent).unwrap();
    let expected = separate.join(paths.final_path.file_name().unwrap());
    fs::write(&expected, b"unchanged record fixture").unwrap();

    let target = paths.final_path.clone();
    let mut writer = PluginDataWriter {
        paths,
        data: data(Role::Post),
    };
    assert!(
        writer.write_atomic(target).is_err(),
        "only the configured record root may receive a save"
    );
    assert_eq!(fs::read(expected).unwrap(), b"unchanged record fixture");
    assert_eq!(fs::read_dir(separate).unwrap().count(), 1);
}

#[cfg(unix)]
#[test]
fn durable_record_save_accepts_the_configured_root_under_an_existing_os_alias() {
    let fixture = tempfile::tempdir().unwrap();
    let directory = fixture.path().join("ordinary-parent");
    fs::create_dir(&directory).unwrap();
    let alias = fixture.path().join("parent-alias");
    std::os::unix::fs::symlink(&directory, &alias).unwrap();
    let paths = super::super::WriterPaths::build(
        &alias.join("record-root"),
        "synthetic-project",
        "synthetic-instance",
        Role::Post,
        "2026-10-08T00:00:00Z",
    );
    let target = paths.final_path.clone();
    let mut writer = PluginDataWriter {
        paths,
        data: data(Role::Post),
    };
    writer.write_atomic(target.clone()).unwrap();
    let saved: PluginDataFile = serde_json::from_slice(&fs::read(target).unwrap()).unwrap();
    assert!(super::super::verify_checksum(&saved));
}

#[test]
fn nonfinite_required_record_number_never_replaces_readable_staging() {
    let root = tempfile::tempdir().unwrap();
    let paths = super::super::WriterPaths::build(
        root.path(),
        "synthetic-project",
        "synthetic-instance",
        Role::Post,
        "2026-10-08T00:00:00Z",
    );
    let mut writer = PluginDataWriter {
        paths,
        data: data(Role::Post),
    };
    writer.append_frame_optional(
        400,
        Some([1.0; 20]),
        Some(1.0),
        Some(1.0),
        -24.0,
        -24.0,
        3.0,
        None,
    );
    writer.flush().unwrap();
    let before = fs::read(&writer.paths.staging_path).unwrap();
    let checksum_before = writer.data.checksum.clone();
    writer.data.frames[0].lufs_m = f64::NAN;
    assert!(
        writer.flush().is_err(),
        "must not write an unreadable required null"
    );
    assert_eq!(fs::read(&writer.paths.staging_path).unwrap(), before);
    assert_eq!(writer.data.checksum, checksum_before);
    assert!(!writer.paths.final_path.exists());
    let read: PluginDataFile = serde_json::from_slice(&before).unwrap();
    assert_eq!(read.frames[0].lufs_m, -24.0);
    assert!(super::super::verify_checksum(&read));
}
include!("plugin_data_write_more_tests.rs");
