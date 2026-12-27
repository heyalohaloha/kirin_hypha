use super::{shared_temp::shared_temp_dir, PlatformPaths, StorageError};
use std::path::{Component, Path, PathBuf};

/// Test runs place every Kirin OS folder under this root instead of the real ones, laid out as on the
/// platform: its home at `home` (macOS `Library/Application Support/Kirin OS`, Windows
/// `AppData/Roaming` and `AppData/Local`) and its temporary folder at `tmp`. The workspace's
/// `.cargo/config.toml` sets it for cargo's runs and `juce_shell/CMakeLists.txt` for the native
/// tests, so a test never writes into the user's Kirin OS folders or a running plug-in's
/// `/tmp/kirin`. xtask clears it; a host never has it.
pub const TEST_STORAGE_ROOT_ENV: &str = "KIRIN_HYPHA_TEST_STORAGE_ROOT";

fn guarded() -> bool {
    cfg!(any(test, feature = "test-support"))
}

pub(super) fn test_storage_root() -> Result<Option<PathBuf>, StorageError> {
    let root = std::env::var_os(TEST_STORAGE_ROOT_ENV)
        .filter(|value| !value.is_empty())
        .map(PathBuf::from);
    if !guarded() {
        return Ok(root);
    }
    let root = root.ok_or(StorageError::MissingEnv(TEST_STORAGE_ROOT_ENV))?;
    if !root.is_absolute()
        || root.parent().is_none()
        || root
            .components()
            .any(|part| matches!(part, Component::ParentDir))
    {
        return Err(StorageError::InvalidTestRoot);
    }
    Ok(Some(root))
}

// Canonicalize existing ancestors, preserving only the not-yet-created suffix.
fn real_directory(path: &Path) -> Result<PathBuf, StorageError> {
    match std::fs::symlink_metadata(path) {
        Ok(_) => {
            let real = path
                .canonicalize()
                .map_err(|_| StorageError::InvalidTestRoot)?;
            if !real.is_dir() {
                return Err(StorageError::InvalidTestRoot);
            }
            Ok(real)
        }
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => {
            let parent = path.parent().ok_or(StorageError::InvalidTestRoot)?;
            let name = path.file_name().ok_or(StorageError::InvalidTestRoot)?;
            Ok(real_directory(parent)?.join(name))
        }
        Err(_) => Err(StorageError::InvalidTestRoot),
    }
}

pub(super) fn checked_test_directory(root: &Path, path: &Path) -> Result<(), StorageError> {
    if guarded() && !real_directory(path)?.starts_with(real_directory(root)?) {
        return Err(StorageError::InvalidTestRoot);
    }
    Ok(())
}

#[cfg(all(test, unix))]
#[test]
fn rejects_existing_ancestor_link_outside_test_root() {
    let box_dir = tempfile::tempdir().unwrap();
    let root = box_dir.path().join("isolated");
    let outside = box_dir.path().join("outside");
    std::fs::create_dir(&root).unwrap();
    std::fs::create_dir(&outside).unwrap();
    std::os::unix::fs::symlink(&outside, root.join("home")).unwrap();
    assert!(matches!(
        checked_test_directory(&root, &root.join("home/not-created")),
        Err(StorageError::InvalidTestRoot)
    ));
    assert!(checked_test_directory(&root, &root.join("tmp/not-created")).is_ok());
}

pub(super) fn current_kirin_tmp_root() -> PathBuf {
    let root = test_storage_root().expect("test storage requires an isolated absolute root");
    let path = root
        .as_ref()
        .map_or_else(shared_temp_dir, |root| root.join("tmp"))
        .join("kirin");
    if let Some(root) = root {
        checked_test_directory(&root, &path).expect("test temp must stay inside its root");
    }
    path
}

pub(super) fn checked_platform_paths(
    root: &Path,
    paths: &PlatformPaths,
) -> Result<(), StorageError> {
    for path in [
        &paths.storage.kirin_os_root,
        &paths.storage.plugin_data_root,
        &paths.kirin_tmp_root,
    ] {
        checked_test_directory(root, path)?;
    }
    Ok(())
}
