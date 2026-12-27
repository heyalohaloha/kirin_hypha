use super::*;
fn c(id: &str, project: &str, daw: Option<&str>, host: Option<u32>) -> PostCandidate {
    PostCandidate {
        instance_id: id.into(),
        project_uuid: project.into(),
        daw_session_id: daw.map(str::to_owned),
        host_process_id: host,
        pair_pre_name: None,
        paired_pre_instance_id: None,
        pair_claimed_at: 0.0,
        path: PathBuf::from(project).join(id).join("post.json"),
    }
}
#[test]
fn same_inventory_keeps_legacy_scope_decisions() {
    let a = c("a", "p", Some("x"), Some(7));
    let b = c("b", "p", Some("y"), Some(7));
    let other = c("z", "q", Some("x"), Some(8));
    assert_eq!(
        broadcast_scope_from_candidates(&[a.clone(), b.clone(), other.clone()], "x", 7),
        vec![a.clone(), b.clone()]
    );
    let split = c("s", "q", Some("y"), Some(7));
    assert_eq!(
        broadcast_scope_from_candidates(&[a.clone(), b, other.clone(), split], "x", 7),
        vec![a, other]
    );
    let host = c("h", "p", None, Some(7));
    let foreign = c("f", "p", None, Some(8));
    assert_eq!(
        broadcast_scope_from_candidates(&[host.clone(), foreign], "", 7),
        vec![host]
    );
    assert!(broadcast_scope_from_candidates(&[], "x", 7).is_empty());
}
