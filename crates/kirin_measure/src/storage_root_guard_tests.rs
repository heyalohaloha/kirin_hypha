use super::{PlatformPaths, StorageError, TEST_STORAGE_ROOT_ENV};

const CHILD: &str = "KIRIN_STORAGE_ROOT_GUARD_TEST_CHILD";

#[test]
fn guard_rejects_missing_empty_or_relative_test_root() {
    if let Some(scenario) = std::env::var_os(CHILD) {
        let value = scenario.to_str().unwrap();
        let resolved = PlatformPaths::default_current();
        if value == "relative" {
            assert!(matches!(resolved, Err(StorageError::InvalidTestRoot)));
        } else {
            assert!(matches!(
                resolved,
                Err(StorageError::MissingEnv(TEST_STORAGE_ROOT_ENV))
            ));
        }
        assert!(std::panic::catch_unwind(PlatformPaths::current_kirin_tmp_root).is_err());
        println!("guard verified: {value}");
        return;
    }
    let exe = std::env::current_exe().unwrap();
    let exact = format!(
        "{}::guard_rejects_missing_empty_or_relative_test_root",
        module_path!().split_once("::").unwrap().1
    );
    for scenario in ["missing", "empty", "relative"] {
        let mut command = std::process::Command::new(&exe);
        command
            .args(["--exact", exact.as_str(), "--nocapture"])
            .env(CHILD, scenario);
        match scenario {
            "missing" => command.env_remove(TEST_STORAGE_ROOT_ENV),
            "empty" => command.env(TEST_STORAGE_ROOT_ENV, ""),
            "relative" => command.env(TEST_STORAGE_ROOT_ENV, "relative-test-dir"),
            _ => unreachable!(),
        };
        let output = command.output().unwrap();
        let observed = String::from_utf8_lossy(&output.stdout);
        assert!(
            output.status.success() && observed.contains(&format!("guard verified: {scenario}")),
            "{scenario}: {observed} {}",
            String::from_utf8_lossy(&output.stderr)
        );
    }
}

#[test]
fn guard_keeps_configured_test_root() {
    let expected = std::env::var_os(TEST_STORAGE_ROOT_ENV).unwrap();
    let expected = std::path::PathBuf::from(expected);
    let paths = PlatformPaths::default_current().unwrap();
    assert!(paths
        .storage
        .kirin_os_root
        .starts_with(expected.join("home")));
    assert_eq!(paths.kirin_tmp_root, expected.join("tmp").join("kirin"));
    assert_eq!(
        PlatformPaths::current_kirin_tmp_root(),
        paths.kirin_tmp_root
    );
}
