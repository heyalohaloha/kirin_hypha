// The scope of an alignment watch and its receipts: written by the owner, read by the Audio Thread
// in one bounded observation.
use super::without_line_comments;
const SCOPE_H: &str = include_str!("../../juce_shell/src/live_compare/LiveCompareAlignScope.h");
const WATCH_H: &str = include_str!("../../juce_shell/src/live_compare/LiveCompareAlignWatch.h");

#[test]
fn alignment_watch_code_avoids_blocking_work() {
    for (name, source) in [
        ("LiveCompareAlignScope.h", SCOPE_H),
        ("LiveCompareAlignWatch.h", WATCH_H),
    ] {
        let code = without_line_comments(source);
        for forbidden in [
            "mutex",
            ".lock(",
            ".lock (",
            "new ",
            "delete ",
            "malloc",
            "calloc",
            "realloc",
            "free(",
            "std::vector",
            "std::string",
            "std::function",
            "std::thread",
            "std::filesystem",
            "fstream",
            "fopen",
            "printf",
            "sleep",
            "wait(",
            "wait (",
            "juce::",
        ] {
            assert!(
                !code.contains(forbidden),
                "{name} must not contain {forbidden}"
            );
        }
        for unbounded in ["while (", "while(", "do {", "compare_exchange_weak"] {
            assert!(
                !code.contains(unbounded),
                "{name} reads once and never spins: {unbounded}"
            );
        }
    }
}

#[test]
fn alignment_scope_compares_its_whole_context() {
    assert!(SCOPE_H.contains("ownerA == other.ownerA && ownerB == other.ownerB"));
    assert!(SCOPE_H.contains("authority == other.authority && format == other.format"));
    assert!(SCOPE_H.contains("return context == other.context && host == other.host;"));
}
