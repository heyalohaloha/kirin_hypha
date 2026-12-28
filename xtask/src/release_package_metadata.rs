use anyhow::{bail, Context, Result};
use std::process::Command;

pub struct BundleEntry {
    pub label: String,
    pub format: String,
    pub file: String,
}

pub struct ManifestInput<'a> {
    pub version: &'a str,
    pub package_leaf: &'a str,
    pub sha256: &'a str,
    pub allow_unsigned: bool,
    pub git_dirty: &'a str,
    pub with_aax: bool,
    pub bundles: &'a [BundleEntry],
    pub update_check: &'a serde_json::Value,
}

pub fn install_text(version: &str, with_aax: bool) -> String {
    let (aax_folder, aax_copy) = if with_aax {
        (
            "   /Library/Application Support/Avid/Audio/Plug-Ins/\n",
            "   AAX (administrator access is required)\n\
             \x20    AAX/Kirin Hypha PRE.aaxplugin and AAX/Kirin Hypha POST.aaxplugin\n\
             \x20    to /Library/Application Support/Avid/Audio/Plug-Ins/\n",
        )
    } else {
        ("", "")
    };
    format!(
        "Kirin Hypha {version}\n\n\
         If you can, use the PKG installer instead. It removes the old copies for you.\n\
         This ZIP holds the plug-ins only, for installing by hand.\n\n\
         1. Quit your DAW.\n\n\
         2. Move every Kirin Hypha PRE and POST in these folders to the Trash.\n\
         \x20  In Finder, choose Go > Go to Folder and paste each path.\n\
         \x20  /Library/Audio/Plug-Ins/VST3/\n\
         \x20  ~/Library/Audio/Plug-Ins/VST3/\n\
         \x20  /Library/Audio/Plug-Ins/Components/\n\
         \x20  ~/Library/Audio/Plug-Ins/Components/\n\
         {aax_folder}\n\
         \x20  Up to 1.1.59 the VST3 names were PRE Kirin Hypha.vst3 and POST Kirin Hypha.vst3.\n\
         \x20  If an old copy stays, your DAW can open the old version.\n\n\
         3. Copy the formats you use. Always copy PRE and POST together, and do not rename them.\n\n\
         \x20  VST3\n\
         \x20    VST3/Kirin Hypha PRE.vst3 and VST3/Kirin Hypha POST.vst3\n\
         \x20    to ~/Library/Audio/Plug-Ins/VST3/\n\n\
         \x20  Audio Unit\n\
         \x20    Audio Unit/Kirin Hypha PRE.component and Audio Unit/Kirin Hypha POST.component\n\
         \x20    to ~/Library/Audio/Plug-Ins/Components/\n\n\
         {aax_copy}\n\
         4. Open your DAW. If Hypha does not appear, scan the plug-ins again.\n"
    )
}

pub fn manifest_json(input: ManifestInput<'_>) -> Result<String> {
    let ManifestInput {
        version,
        package_leaf,
        sha256,
        allow_unsigned,
        git_dirty,
        with_aax,
        bundles,
        update_check,
    } = input;
    let commit = command_stdout(Command::new("git").args(["rev-parse", "HEAD"]))
        .unwrap_or_else(|_| "unknown".to_string());
    let mut s = String::new();
    s.push_str("{\n");
    s.push_str(&format!(
        "  \"updateCheck\": {},\n",
        serde_json::to_string(update_check)?
    ));
    s.push_str(&format!(
        "  \"product\": \"Kirin Hypha\",\n  \"version\": \"{version}\",\n"
    ));
    s.push_str(&format!(
        "  \"commit\": \"{}\",\n",
        json_escape(commit.trim())
    ));
    s.push_str(&format!(
        "  \"package\": \"{package_leaf}.zip\",\n  \"sha256\": \"{sha256}\",\n"
    ));
    s.push_str(&format!(
        "  \"unsigned_smoke_test\": {allow_unsigned},\n  \"git_dirty\": \"{}\",\n",
        json_escape(git_dirty)
    ));
    let ship_set = if with_aax {
        "juce-common-shell+aax"
    } else {
        "juce-common-shell"
    };
    s.push_str(&format!(
        "  \"ship_set\": \"{ship_set}\",\n  \"aax_included\": {with_aax},\n  \"bundles\": [\n"
    ));
    for (index, bundle) in bundles.iter().enumerate() {
        let comma = if index + 1 == bundles.len() { "" } else { "," };
        s.push_str(&format!(
            "    {{ \"label\": \"{}\", \"format\": \"{}\", \"file\": \"{}\" }}{comma}\n",
            json_escape(&bundle.label),
            json_escape(&bundle.format),
            json_escape(&bundle.file)
        ));
    }
    s.push_str("  ]\n}\n");
    Ok(s)
}

fn command_stdout(cmd: &mut Command) -> Result<String> {
    let out = cmd.output().context("spawn command")?;
    if !out.status.success() {
        bail!("command failed: {}", String::from_utf8_lossy(&out.stderr));
    }
    Ok(String::from_utf8_lossy(&out.stdout).to_string())
}

fn json_escape(value: &str) -> String {
    value
        .replace('\\', "\\\\")
        .replace('"', "\\\"")
        .replace('\n', "\\n")
        .replace('\r', "\\r")
}
