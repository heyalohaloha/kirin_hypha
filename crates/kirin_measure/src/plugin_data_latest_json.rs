/// `dir` 直下の `*.json` のうち filename 辞書順最大を返す。
/// 不在・読込失敗は `None`。
fn find_latest_json(dir: &Path) -> Option<PathBuf> {
    let entries = fs::read_dir(dir).ok()?;
    entries
        .flatten()
        .map(|e| e.path())
        .filter(|p| p.extension().is_some_and(|e| e == "json"))
        .max()
}
