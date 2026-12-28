use super::*;

// Only path-shaped labels are dropped; ordinary names stay as typed.
#[test]
fn a_path_shaped_name_is_never_written_to_a_shared_result() {
    for path in [
        "/Volumes/TEST_ONLY/Song",
        concat!("x/Us", "ers/TEST_ONLY"),
        r"C:\TEST_ONLY\Song",
        r"\\TEST_ONLY\share",
        "file://TEST_ONLY",
    ] {
        assert_eq!(share_visible_label(path), "", "{path}");
    }
    for name in ["TEST ONLY song", "A/B", "2Mix", "曲 1", ""] {
        assert_eq!(share_visible_label(name), name);
    }
    for (typed, shown) in [
        ("/Vocal", "Vocal"),
        ("/Drums/Kick", "Kick"),
        ("/曲 1", "曲 1"),
    ] {
        assert_eq!(share_visible_label(typed), shown, "{typed}");
    }
    for path in [
        "/",
        "/private/tmp/TEST_ONLY",
        "/Applications/TEST_ONLY",
        "//server",
    ] {
        assert_eq!(share_visible_label(path), "", "{path}");
    }
}
