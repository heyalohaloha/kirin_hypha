#[test]
fn distinguish_no_curve_from_a_voided_auto_batch() {
    for invalid_bin in [false, true] {
        let p = create();
        assert!(!p.is_null());
        let mut out = Output::default();
        let ctx = std::ptr::addr_of_mut!(out).cast();
        unsafe {
            let name = b"TEST ONLY: no curve";
            kirin_hypha_auto_begin(p, 8, name.as_ptr(), name.len());
            assert_eq!(
                kirin_hypha_auto_accept(p, packet(), 8, 2, 29, 91, 2, 4, 0),
                1
            );
            assert_eq!(kirin_hypha_auto_curves_begin(p, 8, 1), 1);
            if invalid_bin {
                assert_eq!(sample_curve(p, 4), 1);
                assert_eq!(sample_curve_at(p, 4, f64::NAN), 0);
                assert_eq!(kirin_hypha_auto_seal(p, 8, 1), 0);
                assert_eq!(kirin_hypha_measure_file_presentation_for_mode(p, 0), 0);
                assert_eq!(kirin_hypha_measure_file_prepare(p, 0), 0);
                assert_eq!(kirin_hypha_measure_auto_write(p, 0, Some(record), ctx), 0);
                assert!(out.0.is_empty() && out.1.is_empty());
            } else {
                let token = kirin_hypha_auto_seal(p, 8, 1);
                assert_ne!(token, 0);
                let handle = kirin_hypha_measure_file_prepare(p, token);
                assert_ne!(handle, 0);
                assert_eq!(
                    kirin_hypha_measure_auto_write(p, handle, Some(record), ctx),
                    1
                );
                let data: serde_json::Value = serde_json::from_slice(&out.0).unwrap();
                assert_eq!(data["schema"], "hypha.auto.v2");
                assert_eq!(data["reports"]["2"]["stage_run"], 29);
                assert_eq!(data["curves"].as_array().map(Vec::len), Some(0));
                if let Some(dir) = std::env::var_os("KIRIN_HYPHA_TEST_AUTO_READER_FIXTURE_DIR") {
                    let dir = std::path::PathBuf::from(dir);
                    for (name, bytes) in [
                        ("test-only-no-curve.hyphameasure", &out.0),
                        ("test-only-no-curve.csv", &out.1),
                    ] {
                        use std::io::Write;
                        std::fs::OpenOptions::new()
                            .write(true)
                            .create_new(true)
                            .open(dir.join(name))
                            .unwrap()
                            .write_all(bytes)
                            .unwrap();
                    }
                }
            }
            destroy(p);
        }
    }
}

#[test]
fn ordinary_auto_backup_copies_manual_bytes_without_consuming_manual_save() {
    use super::super::auto_file::kirin_hypha_measure_auto_copy_for_backup as copy;
    let owner = create();
    assert!(!owner.is_null());
    let mut backup = Output::default();
    let mut manual = Output::default();
    let backup_ptr = std::ptr::addr_of_mut!(backup).cast();
    let manual_ptr = std::ptr::addr_of_mut!(manual).cast();
    unsafe {
        let name = b"TEST ONLY: independent local backup";
        kirin_hypha_auto_begin(owner, 8, name.as_ptr(), name.len());
        assert_eq!(
            kirin_hypha_auto_accept(owner, packet(), 8, 2, 29, 91, 2, 4, 0),
            1
        );
        assert_eq!(copy(owner, 0, 8, Some(record), backup_ptr), 0);
        assert_eq!(kirin_hypha_auto_curves_begin(owner, 8, 1), 1);
        let token = kirin_hypha_auto_seal(owner, 8, 1);
        let handle = kirin_hypha_measure_file_prepare(owner, token);
        assert_ne!(handle, 0);
        assert_eq!(copy(owner, token, 9, Some(record), backup_ptr), 0);
        assert!(backup.0.is_empty() && backup.1.is_empty());
        assert_eq!(copy(owner, token, 8, Some(record), backup_ptr), 1);
        assert_eq!(
            kirin_hypha_measure_auto_write(owner, handle, Some(record), manual_ptr),
            1
        );
        assert!(!backup.0.is_empty() && !backup.1.is_empty());
        assert_eq!(backup.0, manual.0);
        assert_eq!(backup.1, manual.1);
        assert_eq!(
            kirin_hypha_measure_auto_write(owner, handle, Some(record), manual_ptr),
            0
        );
        destroy(owner);
    }
}

#[test]
fn ordinary_auto_backup_two_display_owners_same_run_do_not_share_inflight_save() {
    use super::super::auto_file::kirin_hypha_measure_auto_copy_for_backup as copy;
    let a = create();
    let b = create();
    assert!(!a.is_null() && !b.is_null() && a != b);
    let mut a_copy = Output::default();
    let mut b_copy = Output::default();
    let mut a_manual = Output::default();
    let mut b_manual = Output::default();
    let mut ignored = Output::default();
    let ax = std::ptr::addr_of_mut!(a_copy).cast();
    let bx = std::ptr::addr_of_mut!(b_copy).cast();
    let am = std::ptr::addr_of_mut!(a_manual).cast();
    let bm = std::ptr::addr_of_mut!(b_manual).cast();
    let no = std::ptr::addr_of_mut!(ignored).cast();
    let a_name = b"TEST ONLY: display A";
    let b_name = b"TEST ONLY: display B";

    unsafe {
        for (owner, name) in [(a, a_name), (b, b_name)] {
            kirin_hypha_auto_begin(owner, 8, name.as_ptr(), name.len());
            assert_eq!(
                kirin_hypha_auto_accept(owner, packet(), 8, 2, 29, 91, 2, 4, 0),
                1
            );
            assert_eq!(kirin_hypha_auto_curves_begin(owner, 8, 1), 1);
        }
        let t_a = kirin_hypha_auto_seal(a, 8, 1);
        let t_b = kirin_hypha_auto_seal(b, 8, 1);
        assert_ne!(t_a, 0);
        assert_ne!(t_b, 0);
        assert_ne!(t_a, t_b);
        let save_a = kirin_hypha_measure_file_prepare(a, t_a);
        let save_b = kirin_hypha_measure_file_prepare(b, t_b);
        assert_ne!(save_a, 0);
        assert_ne!(save_b, 0);
        assert_ne!(save_a, save_b);

        assert_eq!(copy(b, t_a, 8, Some(record), no), 0);
        assert_eq!(copy(a, t_b, 8, Some(record), no), 0);
        assert_eq!(
            kirin_hypha_measure_auto_write(b, save_a, Some(record), no),
            0
        );
        assert_eq!(
            kirin_hypha_measure_auto_write(a, save_b, Some(record), no),
            0
        );
        assert!(ignored.0.is_empty() && ignored.1.is_empty());

        assert_eq!(copy(a, t_a, 8, Some(record), ax), 1);
        assert_eq!(
            kirin_hypha_measure_auto_write(a, save_a, Some(record), am),
            1
        );
        assert_eq!(a_copy.0, a_manual.0);
        assert_eq!(a_copy.1, a_manual.1);

        // Reopening A's local run number does not touch B's already prepared manual write.
        kirin_hypha_auto_begin(a, 8, a_name.as_ptr(), a_name.len());
        assert_eq!(copy(a, t_a, 8, Some(record), no), 0);
        assert_eq!(kirin_hypha_measure_file_prepare(a, t_a), 0);
        assert_eq!(kirin_hypha_measure_file_presentation_for_mode(b, 0), t_b);
        assert_eq!(copy(b, t_b, 8, Some(record), bx), 1);
        assert_eq!(
            kirin_hypha_measure_auto_write(b, save_b, Some(record), bm),
            1
        );
        assert_eq!(b_copy.0, b_manual.0);
        assert_eq!(b_copy.1, b_manual.1);
        assert!(!a_copy.1.is_empty() && !b_copy.1.is_empty());

        for (result, name) in [
            (&a_copy, "TEST ONLY: display A"),
            (&b_copy, "TEST ONLY: display B"),
        ] {
            let stored: serde_json::Value = serde_json::from_slice(&result.0).unwrap();
            assert_eq!(stored["pair_name"], name);
            assert_eq!(stored["context"]["run"], 8);
        }
        assert_ne!(a_copy.0, b_copy.0);
        assert!(ignored.0.is_empty() && ignored.1.is_empty());
        destroy(a);
        destroy(b);
    }
}

#[test]
fn n1807_reason_tokens_roundtrip_through_actual_auto_json_csv_and_copy() {
    use super::super::auto_file::kirin_hypha_measure_auto_copy_for_backup as copy;
    let owner = create();
    assert!(!owner.is_null());
    let mut backup = Output::default();
    let mut manual = Output::default();
    unsafe {
        let name = b"TEST ONLY reason roundtrip";
        kirin_hypha_auto_begin(owner, 8, name.as_ptr(), name.len());
        let p = packet();
        // packet() returns exactly Box<(Part,Receipt)>; only fixture metadata is replaced.
        let mut packet = Box::from_raw(p.cast::<(Part, Receipt)>());
        let tokens = [
            (
                "range_moved_while_recording",
                MeasureState::Varying,
                Some([-3.2, -2.9]),
            ),
            (
                "range_still_settling",
                MeasureState::Varying,
                Some([-3.2, -2.9]),
            ),
            (
                "noise_too_large_for_one_value",
                MeasureState::NotMeasured,
                None,
            ),
            (
                "range_noise_while_recording",
                MeasureState::Varying,
                Some([-3.2, -2.9]),
            ),
            ("aligned", MeasureState::Varying, Some([-3.2, -2.9])),
        ];
        packet.1.metrics = tokens
            .iter()
            .map(|(basis, state, range)| Metric {
                name: "gain",
                unit: "dB",
                value: None,
                spread: None,
                basis,
                state: *state,
                range: *range,
            })
            .collect();
        assert_eq!(
            kirin_hypha_auto_accept(owner, Box::into_raw(packet).cast(), 8, 2, 29, 91, 2, 4, 0),
            1
        );
        assert_eq!(kirin_hypha_auto_curves_begin(owner, 8, 1), 1);
        let token = kirin_hypha_auto_seal(owner, 8, 1);
        let handle = kirin_hypha_measure_file_prepare(owner, token);
        assert_ne!(handle, 0);
        assert_eq!(
            copy(
                owner,
                token,
                8,
                Some(record),
                std::ptr::addr_of_mut!(backup).cast()
            ),
            1
        );
        assert_eq!(
            kirin_hypha_measure_auto_write(
                owner,
                handle,
                Some(record),
                std::ptr::addr_of_mut!(manual).cast()
            ),
            1
        );
        assert_eq!(backup, manual);
        let json: serde_json::Value = serde_json::from_slice(&manual.0).unwrap();
        let saved = json["reports"]["2"]["metrics"].as_array().unwrap();
        assert_eq!(saved.len(), 5);
        let csv = std::str::from_utf8(&manual.1).unwrap();
        let mut lines = csv.lines();
        let header: Vec<_> = lines.next().unwrap().split(',').collect();
        let basis_index = header.iter().position(|x| *x == "basis").unwrap();
        let csv_bases: Vec<_> = lines
            .filter_map(|line| line.split(',').nth(basis_index))
            .collect();
        for (m, (basis, state, range)) in saved.iter().zip(tokens) {
            assert_eq!(m["basis"], basis);
            assert_eq!(m["state"], serde_json::to_value(state).unwrap());
            assert_eq!(m["range"], serde_json::to_value(range).unwrap());
            assert!(m["value"].is_null());
            assert!(csv_bases.contains(&basis));
        }
        destroy(owner);
    }
}
