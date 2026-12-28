// A path-shaped label (home folder, drive, share) never goes into a shared result. A name that
// only starts with "/" (a track called "/Vocal" or "/Drums/Kick") keeps its last part.
pub(crate) fn share_visible_label(raw: &str) -> &str {
    let lower = raw.to_ascii_lowercase();
    let drive =
        raw.as_bytes().get(1) == Some(&b':') && matches!(raw.as_bytes().get(2), Some(b'/' | b'\\'));
    let home = ["/users/", "/home/", "\\users\\", "file://"]
        .iter()
        .any(|p| lower.contains(p));
    if drive || home || raw.starts_with("\\\\") {
        return "";
    }
    match raw.strip_prefix('/') {
        Some(rest) => last_part_of_a_name(rest),
        None => raw,
    }
}

// Where the first part is a folder of the file system, the whole label is a path.
fn last_part_of_a_name(rest: &str) -> &str {
    const ROOTS: [&str; 16] = [
        "applications",
        "bin",
        "dev",
        "etc",
        "home",
        "library",
        "mnt",
        "media",
        "opt",
        "private",
        "system",
        "tmp",
        "users",
        "usr",
        "var",
        "volumes",
    ];
    let first = rest.split('/').next().unwrap_or_default();
    if first.is_empty() || ROOTS.iter().any(|root| first.eq_ignore_ascii_case(root)) {
        return "";
    }
    rest.rsplit('/').next().unwrap_or_default()
}
