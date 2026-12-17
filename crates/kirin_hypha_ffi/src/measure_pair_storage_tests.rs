//! B-01 (Astra audit MAIN1216-2223): PRE and POST are separate binaries and,
//! for a fresh insert, each generates its own saved project UUID. The selected
//! PRE's namespace names the measurement; the POST's own ID is checked but is
//! never required to equal it.
use super::*;

fn put(dest: &mut [u8; 65], value: &str) {
    *dest = [0; 65];
    dest[..value.len()].copy_from_slice(value.as_bytes());
}

fn pair(pre_project: &str, post_project: &str) -> Pair {
    // Pair is a plain repr(C) record of integers and byte arrays.
    let mut pair: Pair = unsafe { std::mem::zeroed() };
    put(&mut pair.pre.project, pre_project);
    put(&mut pair.post.project, post_project);
    pair
}

const PRE: &str = "6f1c2a4e-1111-4c8e-9d2b-0a1b2c3d4e5f";
const POST: &str = "9a8b7c6d-2222-4e5f-8a9b-1c2d3e4f5a6b";

#[test]
fn fresh_identity_cross_role_uses_the_selected_pre_namespace() {
    assert_eq!(measure_pair_storage_project(&pair(PRE, POST)), Some(PRE));
    // The order of the roles decides the namespace, not which ID is larger.
    assert_eq!(measure_pair_storage_project(&pair(POST, PRE)), Some(POST));
}

#[test]
fn equal_saved_projects_still_use_the_pre_namespace() {
    assert_eq!(measure_pair_storage_project(&pair(PRE, PRE)), Some(PRE));
}

#[test]
fn unsafe_path_component_on_either_role_is_denied() {
    for bad in ["", "..", "a/b", "a\\b", "x_q_y"] {
        assert_eq!(
            measure_pair_storage_project(&pair(bad, POST)),
            None,
            "PRE {bad:?}"
        );
        assert_eq!(
            measure_pair_storage_project(&pair(PRE, bad)),
            None,
            "POST {bad:?}"
        );
    }
}

#[test]
fn unterminated_or_padded_project_is_denied() {
    let mut full = pair(PRE, POST);
    full.post.project = [b'a'; 65];
    assert_eq!(measure_pair_storage_project(&full), None);
    let mut trailing = pair(PRE, POST);
    trailing.pre.project[PRE.len() + 1] = b'x';
    assert_eq!(measure_pair_storage_project(&trailing), None);
}
