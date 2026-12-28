use super::*;

// Windows Cubase 16 reports its executable basename; the OS file shows the product name.
// The serializer path itself is covered by the Sonar.exe round trip in measure_export_tests.rs.
#[test]
fn cubase_16_windows_basename_reads_as_cubase_16_in_the_os_file() {
    for raw in ["Cubase16", "CUBASE16.EXE", "Cubase16.exe"] {
        assert_eq!(os_daw_label(raw), "Cubase 16");
    }
    for raw in [
        "Cubase16 Scanner.exe",
        "Cubase 16.0",
        r"C:\Apps\Cubase16.exe",
    ] {
        assert_eq!(os_daw_label(raw), raw);
    }
}

#[test]
fn live_display_origin_matches_kirin_os_without_relabeling_helpers() {
    assert_eq!(os_daw_label("Live"), "Ableton Live");
    for unknown in [
        "Live Scanner",
        "Live.exe",
        "Live Background",
        "/Applications/Live",
    ] {
        assert_eq!(os_daw_label(unknown), unknown);
    }
}

#[test]
fn windows_aax_basename_is_only_a_measure_display_label() {
    for name in ["ProTools", "PROTOOLS", "ProTools.exe", "Pro Tools.exe"] {
        assert_eq!(os_daw_label(name), "Pro Tools");
    }
    for other in [
        "ProTools Scanner",
        "ProTools Helper",
        r"C:\Apps\ProTools.exe",
    ] {
        assert_eq!(os_daw_label(other), other);
    }
}

// Exact names from the normal configuration/source fixtures. Display projection
// only, shared by SIGNAL/SOUND v1 and AUTO v2. Other variants need new evidence.
#[test]
fn known_ableton_and_bitwig_display_names_do_not_match_nearby_processes() {
    for raw in ["Ableton Live 12 Suite", "Ableton Live 12 Suite.exe"] {
        assert_eq!(os_daw_label(raw), "Ableton Live");
    }
    for raw in [
        "BitwigPluginHost-ARM64-NEON",
        "BitwigAudioEngine-ARM64-NEON",
        "BitwigPluginHost-X64-SSE41",
        "BitwigPluginHost-X64-SSE41.exe",
        "BitwigAudioEngine-X64-AVX2",
        "BitwigAudioEngine-X64-AVX2.exe",
    ] {
        assert_eq!(os_daw_label(raw), "Bitwig Studio");
    }
    for raw in [
        "Ableton Live 12 Suite 2",
        "BitwigPluginHost-",
        "BitwigPluginHost-ARM64-NEON-debug",
        r"C:\Apps\BitwigPluginHost-X64-SSE41.exe",
    ] {
        assert_eq!(os_daw_label(raw), raw);
    }
}
