use anyhow::{bail, Result};

// Scope check for this CMake contract's line-oriented if/elseif/else/endif spelling.
// Nested commands in the positive APPLE branch do not require exact text adjacency.
pub(super) fn verify_apple_au_resource_usage(cmake: &str) -> Result<()> {
    const HOOK: &str = "hypha_au_resource_usage";
    const ERROR: &str = "AU resourceUsage post-build step must be APPLE-only";
    let mut apple_branches = Vec::new();
    let mut calls = 0;
    for line in cmake.lines() {
        if line.trim_start().starts_with("#[") {
            bail!("{ERROR}: unsupported bracket-comment syntax");
        }
        let text = line.split_once('#').map_or(line, |(code, _)| code).trim();
        let Some((command, args)) = text.split_once('(') else {
            if text.contains(HOOK) {
                bail!("{ERROR}: unsupported hook syntax");
            }
            continue;
        };
        match command.trim() {
            "if" => apple_branches.push(args.trim() == "APPLE)"),
            "elseif" | "else" => {
                let Some(branch) = apple_branches.last_mut() else {
                    bail!("{ERROR}: unbalanced CMake branch");
                };
                *branch = false;
            }
            "endif" if apple_branches.pop().is_none() => {
                bail!("{ERROR}: unbalanced CMake branch");
            }
            _ => {}
        }
        if text.contains(HOOK) {
            if command.trim() != HOOK
                || args.trim() != "${TARGET})"
                || !apple_branches.contains(&true)
            {
                bail!("{ERROR}: unguarded or unrecognized hook");
            }
            calls += 1;
        }
    }
    if !apple_branches.is_empty() || calls != 1 {
        bail!("{ERROR}: expected exactly one guarded hook");
    }
    Ok(())
}
