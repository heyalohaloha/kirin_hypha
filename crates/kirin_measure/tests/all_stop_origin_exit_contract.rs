//! An originator leaving must not revoke the request before other POSTs consume it.

#[test]
fn originator_exit_must_not_unconditionally_delete_all_stop() {
    let paths = [
        (
            "POST I/O shutdown",
            include_str!("../src/io_thread_post_shutdown.rs"),
            "all_stop_signal::delete_stop_broadcast(",
        ),
        (
            "POST Drop",
            include_str!("../../hypha_post/src/lib.rs"),
            "match delete_stop_broadcast(",
        ),
    ];
    let unprotected: Vec<_> = paths
        .iter()
        .filter(|(_, source, call)| source.contains(call))
        .map(|(label, _, _)| *label)
        .collect();
    assert!(
        unprotected.is_empty(),
        "originator exit unconditionally revokes All Stop in {unprotected:?}"
    );
}
