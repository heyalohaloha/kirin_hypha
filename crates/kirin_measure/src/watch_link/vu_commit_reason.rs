//! Non-realtime Watch sender diagnostic; never guess ownership from errno.
use std::{cell::Cell, io};
pub(super) fn classify(
    eligible: impl Fn() -> bool,
    commit: impl FnOnce(&dyn Fn() -> bool) -> io::Result<()>,
) -> Result<(), &'static str> {
    let denied = Cell::new(false);
    let result = commit(&|| {
        let yes = eligible();
        if !yes {
            denied.set(true);
        }
        yes
    });
    match result {
        Ok(()) => Ok(()),
        Err(_) if denied.get() => Err("commit_eligibility_changed"),
        Err(e) if e.kind() == io::ErrorKind::PermissionDenied => Err("commit_permission_denied"),
        Err(_) => Err("commit_io_failed"),
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    fn interrupted() -> io::Result<()> {
        Err(io::ErrorKind::Interrupted.into())
    }
    #[test]
    fn successful_or_failed_commit_has_the_actual_cause_not_just_interrupted_errno() {
        assert_eq!(
            classify(
                || true,
                |g| {
                    assert!(g());
                    Ok(())
                }
            ),
            Ok(())
        );
        assert_eq!(
            classify(
                || false,
                |g| {
                    assert!(!g());
                    interrupted()
                }
            ),
            Err("commit_eligibility_changed")
        );
        assert_eq!(
            classify(|| true, |_g| interrupted()),
            Err("commit_io_failed")
        );
        assert_eq!(
            classify(
                || true,
                |g| {
                    assert!(g());
                    interrupted()
                }
            ),
            Err("commit_io_failed")
        );
        assert_eq!(
            classify(|| true, |_g| Err(io::ErrorKind::PermissionDenied.into())),
            Err("commit_permission_denied")
        );
    }
}
