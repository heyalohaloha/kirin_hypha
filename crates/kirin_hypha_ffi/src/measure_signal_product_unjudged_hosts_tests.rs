//! Hosts without a judged row stay closed, whatever their own fixtures prove.
use super::*;

#[test]
fn n1614_shipped_entry_does_not_bootstrap_the_unjudged_pair_fixtures() {
    const MAC: Row = Row {
        os: "macOS 24G720",
        ..CUBASE_WIN
    };
    let rows = [
        relative(Row {
            executable: "Cubase 14",
            ..MAC
        }),
        relative(Row {
            executable: "Ableton Live 12 Suite",
            ..CUBASE_WIN
        }),
        relative(Row {
            executable: "BitwigPluginHost-X64-SSE41",
            ..CUBASE_WIN
        }),
    ];
    for row in rows {
        let at = spec(row);
        for automatic in [0, 1] {
            let mut why = 0;
            let owner = prepare(&at, -1_800, automatic, None, None, &mut why);
            assert!(owner.is_none(), "{} mode {automatic}", row.executable);
            assert_eq!(
                why, 6,
                "{} mode {automatic}: stopped before any pilot begins",
                row.executable
            );
            let mut changed = at;
            changed.pair.post.host.clock_source = 0;
            let owner = prepare(&changed, -1_800, automatic, None, None, &mut why);
            assert!(owner.is_none());
            assert_eq!(
                why, 1,
                "{} mode {automatic}: broken pair dispatch",
                row.executable
            );
        }
    }
}
