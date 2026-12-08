#[cfg(test)]
mod post_controls_parity_tests {
    use super::*;
    use kirin_measure::license::{show_note_button, show_save_button};

    /// Legacy editor-control state replica retained for the non-shipping prototype editors.
    struct PostVis {
        keep_visible: bool,
        keep_enabled: bool,
        os_info: bool,
        stop: bool,
        mark: bool,
    }

    fn cpp_post_controls_update(
        recording: bool,
        license_code: u8,
        pair_non_empty: bool,
        mark_picker_open: bool,
    ) -> PostVis {
        let os = license_code == 0;
        PostVis {
            keep_visible: !recording,
            keep_enabled: !recording && os && pair_non_empty,
            os_info: !recording && !os,
            stop: recording && !mark_picker_open,
            mark: recording && os && !mark_picker_open,
        }
    }

    #[test]
    fn post_controls_visibility_matches_rust_license_helpers() {
        for license in [License::Os, License::Sense, License::Unknown] {
            let code = license_to_abi(license);
            for &recording in &[false, true] {
                for &pair in &[false, true] {
                    for &picker_open in &[false, true] {
                        let v = cpp_post_controls_update(recording, code, pair, picker_open);
                        assert_eq!(v.keep_visible, !recording);
                        assert_eq!(
                            v.keep_enabled,
                            !recording && show_save_button(license) && pair,
                            "keep parity: {license:?} rec={recording} pair={pair}"
                        );
                        assert_eq!(
                            v.stop,
                            recording && !picker_open,
                            "stop parity: {license:?} rec={recording} picker={picker_open}"
                        );
                        assert_eq!(
                            v.mark,
                            recording && show_note_button(license) && !picker_open,
                            "mark parity: {license:?} rec={recording} picker={picker_open}"
                        );
                    }
                }
            }
        }
    }

    #[test]
    fn os_information_is_visible_for_every_unowned_license() {
        for license in [License::Os, License::Sense, License::Unknown] {
            let code = license_to_abi(license);
            let v = cpp_post_controls_update(false, code, true, false);
            assert_eq!(
                v.os_info,
                license != License::Os,
                "OS information visibility: {license:?}"
            );
            assert!(
                !(v.keep_enabled && v.os_info),
                "enabled Keep and OS requirement must be exclusive: {license:?}"
            );
        }
    }
}
