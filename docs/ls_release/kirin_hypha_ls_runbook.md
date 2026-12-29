# Kirin Hypha Lemon Squeezy Release Runbook

> Hypha 1.1.60 uses the HP and GitHub Release only, not Lemon Squeezy.
> Follow the [current release entry](../hypha_release_entry.md); LS stages below describe the legacy optional channel.

Purpose: build the Kirin Hypha macOS installer package safely, verify it locally, let an authorized release operator upload it to Lemon Squeezy, then verify the uploaded file against local release state.

Release-operator state is local-only and ignored by Git. Public artifact facts are emitted as `.json` and `.sha256` sidecars under `dist/` and published with the corresponding GitHub Release.

## Distribution channels (ALL updated every release)

Kirin Hypha ships through three release surfaces. Updating only one leaves the others on the old version.

1. **Lemon Squeezy (paid)** — the signed/notarized installer `.pkg`, delivered inside the existing Kirin OS / Kirin Sense products. Phases 0–7 below.
2. **HP free download** — the EN/JA "Download for macOS — Free" buttons use
   `/downloads/kirin-hypha/macos`, which redirects to the signed/notarized Universal `.pkg`
   selected by the central release record. The same GitHub Release must also contain the
   signed/notarized Universal `.zip` for manual recovery. See **"HP Free Download Channel"** below.
3. **Windows** — one Authenticode-signed Inno Setup `.exe` containing PRE and POST. Public CI
   validates the exact source commit. A reviewed private unsigned producer builds its VST3
   bundles on windows-latest; approved signing hosts import that qualified output and produce
   and verify the signed installer. AAX releases add verified PACE+Authenticode AAX to the same
   installer; the manual VST3 `.zip` is fallback-only. See **"Windows VST3 Channel"** below.

The macOS LS and normal HP downloads use the same signed/notarized Universal `.pkg`. The
required recovery `.zip` packages the same signed/notarized bundles from Phase 1. Windows uses
the qualified JUCE VST3 output from that private unsigned producer; held public-CI binary
uploads do not supply the formal candidate.

Optional update verification uses the same explicitly approved RSA public key for every role,
format and OS. Empty is the explicit default and disables checking; stale CMake caches do not
enable it. The current formal Windows producer/import route accepts only an empty key;
do not use `--init --update-public-key` for a release including Windows. Enabling it requires
script/factory changes, trusted-closure review and new runs first. Public CI key inputs do not
produce a formal candidate. See the [release entry](../hypha_release_entry.md) for this boundary. Every package
records `updateCheck` with the canonical key SHA-256 and hashes of the actual distributed
binaries. macOS verifies expanded PKG/extracted ZIP bytes and their plist/key markers, requiring
both ARM64/Intel fat slices to carry the same key and retaining each slice hash; Windows
ties the signed PRE/POST VST3/AAX markers to the installer payload and signed AAX provenance.
The freeze binds the approved key, and the offline manifest producer rejects a different signer.
Previous artifacts missing this evidence cannot qualify as a newly enabled update build.

Private Windows handoffs must preserve the original signed-full artifact ZIP. Pin the reviewed
factory commit and promotion run in the release profile; qualify candidate and promotion origins,
artifact IDs/digests and the actual ZIP/local delivery inventory through the release entry. Promotion
preserves the original candidate manifest; a successful run alone is not an accepted factory origin.
Keep both candidate and signed-full artifacts available through distribution (A5), including
pending-report resumes. Follow the four operator gates in the
[distribution gate](../provenance/distribution_gate.md):

1. Before Windows AAX signing, and before build_only if it runs first, record effective repository
   retention, every workflow upload's retention, the same reviewed factory commit, owner dates
   and margin for all stages, both signing budgets and signing-host availability. Candidate signing
   must fit both 3-day input handoffs; A5 must fit candidate signing plus effective retention.
2. Before candidate signing, qualify both actual input artifacts, commits, digests and deadlines
   with job-time margin; recheck repository retention, concurrency and budget. Rebuild an expired
   unsigned VST3 input without signing; expired signed AAX needs a qualification decision.
   Record the candidate's actual ID and deadline immediately after upload.
3. After promotion, before coordinator --execute or macOS signing/notarization/PACE, qualify both
   actual artifacts, original signed-full ZIP and full tree, and planned A3/A4/A5 against the earlier
   deadline. Input format checking does not query expiry before macOS operations.
4. Before A4 host acceptance and each A5 resume, GET both deadlines again; do not start A4 if A5
   cannot fit the earlier deadline with margin.

Public CI precedes build_only and Windows AAX signing; candidate signing, Windows external validation
and promotion precede the coordinator. Windows external validation is not A3: A3 is freeze after
windows and before A4. build_only has its own concurrency group and may run beside Windows AAX
signing; AAX signing, candidate signing, requalification and promotion share the signing group,
so wait for each of those runs to finish before dispatching the next. Expiry never authorizes
automatic re-signing.

## Files

- Runbook: `docs/ls_release/kirin_hypha_ls_runbook.md`
- Local state template: `docs/ls_release/kirin_hypha_ls_state.example.json`
- Local state: `release_state/kirin_hypha_X.Y.Z_ls.state.json` (ignored; never commit)
- Build script: `scripts/ls_release/build_kirin_hypha_pkg.mjs`
- Dry-run script: `scripts/ls_release/kirin_hypha_ls_dry_run.mjs`
- Full release set script: `scripts/ls_release/build_kirin_hypha_release_set.mjs`
- Windows installer build: `scripts/windows/build-installer.mjs`
- Windows installer verification: `scripts/windows/verify-installer.ps1`
- Windows fallback ZIP: `scripts/ls_release/build_kirin_hypha_windows_vst3_zip.mjs`

## Boundaries

- Do not upload unsigned packages to Lemon Squeezy.
- The signed package requires a `Developer ID Installer` certificate. `Developer ID Application` is sufficient for the plug-in bundles, but not for the installer package.
- Lemon Squeezy displays file sizes as rounded MiB labels. Compare local bytes to `bytes / 1024 / 1024`, rounded to 2 decimals.
- Kirin Hypha is delivered through configured existing products, not through a new standalone product unless the distribution policy changes.
- Product IDs, variant IDs, admin URLs, upload readiness, and operator notes belong only in the ignored local state file.
- The release operator builds and verifies the package, provides the Apple `Developer ID Installer` certificate when needed, and performs the browser upload if no authenticated automation is available.
- Windows is part of the release set. If the current signed installer artifact, all required signed
  payload surfaces, CI install/uninstall result, or external DAW validation is missing, the release
  is blocked instead of silently shipping macOS only. An AAX release requires PRE/POST AAX on both
  operating systems from the same commit.

## Validation-first source order

Do not select a version, upload, tag, or publish while the product commit is still changing. Signing
and notarization of a non-public candidate are validation steps, not publication approval. Use this
order for every release:

1. Record the candidate product branch and its exact 40-character commit. Treat a later commit as a
   new candidate that must repeat the preliminary product gates.
2. Validate that product commit locally before starting release integration. Do not reuse evidence
   from an older product commit.
3. Integrate the distribution-procedure commit into the validated product line and choose the next
   unused version. The integration commit remains the exact release source. `readReleaseSourceIdentity`
   reads its B number, or borrows the highest B number from an identical-tree numbered commit when
   a merge subject omits the number. A different tree never supplies the number.
   Numberless shallow PR/main checkouts are allowed only for unsigned CI diagnostics:
   their metadata records a null build number and the exact HEAD, with a DIAGNOSTIC ZIP label.
   Signed/distribution producers require a numbered source (or an identical-tree numbered commit
   available in their full-history checkout). A caller-supplied number cannot qualify another source. Integration is required
   because the pinned signing factory executes `scripts/windows/build-installer.mjs` from the checked-out
   Hypha source. If any trusted distribution file changed, review it and update the
   private factory's SHA-256 allowlist in the same integration step.
   The tracked `scripts/windows/inno-sign-codesigntool.mjs` stages Inno's temporary uninstaller
   as an executable and keeps unsigned inputs intact until signing output is checked. The factory
   must not rewrite this hook or `build-installer.mjs` after checkout. Apply the approved JUCE patch
   stack and pass the clean-source gate before signing. Pin the preceding public release tag for
   the upgrade test; do not silently reuse a stale hard-coded baseline.
4. Record the resulting integration commit as the release candidate. Run the complete local suites,
   macOS/AU CI, and Windows CI/pluginval for that exact commit and version. This commit, not its
   pre-integration parent, owns the release evidence.
5. Build the non-public signed/notarized candidates from that exact commit. This includes the macOS
   AU/VST3 bundles and the signed Windows installer. When AAX is selected for the release, it also
   includes the macOS and Windows PACE-signed AAX pairs. Record every artifact hash before host
   validation. Do not upload these candidates to a public channel yet.
6. Run the required macOS and Windows DAW/Pro Tools checks against those candidates. The Windows
   factory must also run install, same-version reinstall, prior-public-version upgrade, uninstall,
   pluginval, signature, and payload-hash verification against the exact signed installer. Do not
   substitute an older commit's evidence or an unsigned binary where the final signed binary is
   required.
   The required actual hosts are Intel macOS AU/VST3/AAX and Windows x64 VST3/AAX; other actual
   hosts are additional checks. Both macOS Universal slices and arm64 automated CI remain required.
7. After every release-candidate gate is green, package and publish all three channels using the
   already verified signed bundle/installer hashes. Do not rebuild, resign, change source, or change
   version after validation; any byte change creates a new candidate and repeats the affected gates.

If any exact commit, CI run ID, external-validation receipt, or artifact hash differs between steps,
stop and restart from the affected validation step. Never advance a release by branch name alone.

## Immutable Release Provenance

Published artifacts, their filenames, checksums, signatures, and embedded manifests remain unchanged after publication. If necessary repository maintenance rewrites a release commit:

1. Compare the original artifact commit with the rewritten commit across every tracked path outside the intentionally removed path.
2. Proceed only when that comparison is tree-identical.
3. Add the original artifact commit, current public commit, removed path, verification result, and canonical filtered-tree digest to `docs/release_commit_map.json`. The digest format is `git-ls-tree-r-z-v1`: SHA-256 over the NUL-terminated records emitted by `git ls-tree -r -z --full-tree <commit>` after removing records whose path starts with the declared excluded prefix.
4. Add the same mapping to the existing GitHub Release notes.
5. Recheck the published asset hashes, signatures, and notarization without replacing the assets.

Do not rename, regenerate, or re-upload an existing artifact merely to make its embedded commit match rewritten history. The original commit is part of the artifact's immutable build record; the additive mapping preserves the audit trail.

## One Script Release Set

For the end-to-end workflow through HP upload, start with
[`node scripts/build_hypha.mjs --release`](../hypha_release_entry.md).
It reuses the approved producers below and adds candidate-bound acceptance checkpoints,
LS verification, immutable GitHub Release publication, EN/JA HP updates, the HP repository's
standard staged production deployment, and download read-back. It does not skip host gates,
automate an unavailable LS upload interface, or infer publication approval from a build request.

After promotion and before coordinator --execute or macOS signing/notarization/PACE, close Gate 3
of the distribution gate above. Qualify candidate and promotion origins against the reviewed factory
commit and retain the original signed-full ZIP and complete extracted inventory. Gate 4 rechecks
deadlines before A4 and each A5 resume. After the macOS bundles are built/notarized, the release entry
invokes the packaging helper below. A standalone helper call does not replace these operator gates,
factory API/origin/archive qualification or host acceptance:

Run:

```bash
node scripts/ls_release/build_kirin_hypha_release_set.mjs \
  --windows-installer-dir dist/WINDOWS_CI/KirinHypha-Windows-signed-full
```

This verifies the downloaded signed Windows installer and its sidecars, runs Windows static gates,
builds the macOS `.pkg` shared by LS and the normal HP download, and builds the required
macOS recovery `.zip` for the same GitHub Release.

If the Windows artifact is missing, the script fails before reporting release ready. Do not use `--skip-windows-package` for a public release.

For an AAX release, select the format at the top-level command so it is propagated to both macOS
packages and enforced against the Windows manifest:

```bash
node scripts/ls_release/build_kirin_hypha_release_set.mjs \
  --with-aax \
  --windows-installer-dir dist/WINDOWS_CI/KirinHypha-Windows-signed-full
```

The command rejects a Windows AAX installer when `--with-aax` was omitted, and rejects a VST3-only
installer when it was selected. macOS AAX bundles must carry the exact current commit, `clean
source`, explicit distribution intent, and Native-only stamps. Kimera is optional and its absence
does not block release. Windows AAX must carry the equivalent signed
provenance sidecar, whose hash and PRE/POST hashes are bound into the installer manifest. In both
cases, same-version bundles from an older commit cannot be packaged.

## Phase 0: Read State

```bash
sed -n '1,220p' docs/ls_release/kirin_hypha_ls_runbook.md
mkdir -p release_state
cp docs/ls_release/kirin_hypha_ls_state.example.json \
  release_state/kirin_hypha_X.Y.Z_ls.state.json
```

Replace `X.Y.Z` and populate the local artifact and product-target fields. Check current state:

```bash
node scripts/ls_release/kirin_hypha_ls_dry_run.mjs \
  --state release_state/kirin_hypha_X.Y.Z_ls.state.json
```

Before the first signed package exists, this intentionally fails because the `.pkg` artifact and state hashes are not populated.

## Phase 1: Build Source Bundles

If the four source bundles are not already current, rebuild and notarize them:

```bash
scripts/build_juce_universal.sh
cargo run --package xtask -- notarize
```

The macOS source ship set is the JUCE common shell in both formats:

- `juce_shell/build-universal/.../AU/Kirin Hypha PRE.component`
- `juce_shell/build-universal/.../AU/Kirin Hypha POST.component`
- `juce_shell/build-universal/.../VST3/Kirin Hypha PRE.vst3`
- `juce_shell/build-universal/.../VST3/Kirin Hypha POST.vst3`

After the Pro Tools release gates are complete, the same macOS deliverables may also contain the
separately built PRE/POST AAX bundles from `build-aax-universal/`. AAX remains opt-in so the normal
GPL checkout does not require the external SDK or PACE tools. It is a format inside the existing
macOS and Windows deliverables, not a fourth release channel.

The AAX release build must be created through `scripts/build_aax_universal.sh --sign`. That command
requires the exact Kirin PACE and Developer ID identities, freezes the signed PRE/POST pair into a
hash-addressed archive with a complete content manifest, and submits that archive to Apple. It
writes `build-aax-universal/kirin-hypha-macos-aax-notarization.json` only after `notarytool submit`,
`notarytool info`, and the preserved `notarytool log` agree on the Accepted job and archive name.
The archive, manifest, and log remain under `build-aax-universal/aax-notarization/<sha256>/`.
A v1, signature-only, or diagnostic receipt is never accepted by either macOS packaging path.

The required macOS recovery ZIP also carries an exact copy of the accepted receipt at
`AAX/kirin-hypha-macos-aax-notarization.json`. Post-extraction verification rejects a missing or
different copy, so the public artifact retains the notarization submission and PRE/POST hash binding.

## Phase 2: Build Installer Package

Public release package:

```bash
node scripts/ls_release/build_kirin_hypha_pkg.mjs
```

Release candidate including AAX:

```bash
node scripts/ls_release/build_kirin_hypha_pkg.mjs --with-aax
```

The four source, installed, archive, executable, display-name, and VST3 CID contracts come from
`config/hypha_macos_ship_bundles.json`. Before `pkgbuild`, the script verifies the exact payload
layout—including the VST3 outer names, which must match the executables so that PRE can find POST—against each bundle's `CFBundleExecutable`.
With `--with-aax`, the separate AAX manifest requires exactly PRE and POST, verifies the exact source
commit, clean-source/distribution/Native-only stamps, a recorded optional Kimera state, Universal architecture, exact Apple and PACE signer
identities, secure timestamp, accepted notarization archive/log receipt, and PACE symlink integrity.
It reconfirms the receipt online with `notarytool info` and `notarytool log`, materializes AAX only
from the verified submitted archive, expands the finished pkg, and compares the complete bundle
trees again. It never rereads AAX payload from the mutable build directory. Every AAX directory copy uses
`ditto`; the final pkg is separately submitted to Apple and stapled as the distributed outer
container.

This writes:

- `dist/LS_UPLOAD/Kirin-Hypha-X.Y.Z-macOS-Universal.pkg`
- `dist/LS_UPLOAD/Kirin-Hypha-X.Y.Z-macOS-Universal.pkg.sha256`
- `dist/LS_UPLOAD/Kirin-Hypha-X.Y.Z-macOS-Universal.pkg.json`

Unsigned smoke package, for payload testing only:

```bash
KIRIN_SKIP_PKG_SIGN=1 KIRIN_SKIP_PKG_NOTARIZE=1 \
  node scripts/ls_release/build_kirin_hypha_pkg.mjs --with-aax
```

The smoke package is written under `/tmp/kirin_hypha_pkg_smoke/` and is named `UNSIGNED-DO-NOT-UPLOAD`.
The outer smoke pkg is unsigned, but included AAX bundles must still pass both PACE and Apple gates.

## Phase 3: Update State

After a signed package is built, print current artifact facts:

```bash
node scripts/ls_release/kirin_hypha_ls_dry_run.mjs \
  --state release_state/kirin_hypha_X.Y.Z_ls.state.json \
  --print-artifacts-json
```

Copy the printed `size`, `sha512`, `sha256`, and `lsDisplaySize` values into the ignored local state file. These artifact facts must match the generated public `.pkg.json` sidecar.

## Phase 4: Verify Local Package

```bash
node scripts/ls_release/kirin_hypha_ls_dry_run.mjs \
  --state release_state/kirin_hypha_X.Y.Z_ls.state.json \
  --with-apple-verification
```

The local verification checks:

- PKG exists.
- Byte size matches state.
- SHA-512 matches state.
- SHA-256 matches state.
- Lemon Squeezy display size matches state.
- `pkgutil --payload-files` includes the four expected plug-in bundles.
- `pkgutil --check-signature` passes.
- `spctl -t install` accepts the package.
- `xcrun stapler validate` passes.

## Phase 5: Upload To Lemon Squeezy

The authorized release operator uploads only:

- `dist/LS_UPLOAD/Kirin-Hypha-X.Y.Z-macOS-Universal.pkg`

Upload the package to every product configured in the ignored local state. Do not copy product IDs or admin URLs into tracked documentation.

Do not upload:

- `*-UNSIGNED-DO-NOT-UPLOAD.pkg`
- intermediate component packages
- old zip packages, once the product has moved to installer delivery

## Phase 6: Verify Lemon Squeezy After Upload

After manual upload, verify product/variant association, published live files and exact byte sizes with read-only API requests:

```bash
node scripts/ls_release/kirin_hypha_ls_dry_run.mjs \
  --state release_state/kirin_hypha_X.Y.Z_ls.state.json \
  --with-ls-api
```

Supply the credential at runtime through `LEMONSQUEEZY_API_KEY` or a Keychain entry selected by
`LEMONSQUEEZY_API_KEYCHAIN_SERVICE`. Never put its value in state, commands, fixtures or logs.
API metadata verification supplements the retained per-product actual download/hash evidence; it does not replace it.
See [prepublication preparation](../release/prepublication_preflight.md) for the manual login and permission checks.

## HP Free Download Channel (GitHub Release + Vercel)

The current HP uses the signed `.pkg` as the primary macOS download and retains the `.zip`
on the release page for manual recovery. Update the actual EN/JA PKG and Windows EXE links,
version/date/format labels and their tests together; do not regress that established installer
entry to ZIP-only.

The EN/JA "Download for macOS — Free" buttons use `/downloads/kirin-hypha/macos`. The
central `updates/hypha.json` record selects the GitHub Release PKG URL, actual bytes and SHA-256:
`https://github.com/heyalohaloha/kirin_hypha/releases/download/vX.Y.Z/Kirin-Hypha-X.Y.Z-macOS-Universal.pkg`.
The stable route must return a 302 to that exact URL with `no-store`; the public download is
read back through the same route and checked against the selected bytes and SHA-256.

This is a SEPARATE delivery channel from Lemon Squeezy and MUST be updated on every release.
The normal download uses the verified Phase 2 PKG. The recovery ZIP reuses the signed/notarized
Phase 1 bundles and remains a required asset in the same Release; it is not the normal HP link.

### HP-1: Build the required recovery `.zip` (signed bundles → Universal ZIP)

```bash
cargo run --package xtask -- release-package
# -> dist/Kirin-Hypha-X.Y.Z-macOS-Universal.zip (+ .zip.sha256, release-manifest.json)
# verify_sources refuses ad-hoc/unsigned bundles, so this only succeeds after `notarize`.
```

After the Pro Tools and same-commit Windows AAX gates are complete, add `--with-aax`. The command
uses `ditto` to stage and create the zip, extracts the completed zip, and re-runs the exact AAX
signature, identity, hash, accepted-notarization-receipt, and symlink gates.

Do not publish a macOS AAX artifact while the matching Windows installer lacks PRE/POST AAX. When
using `--with-aax`, add both AAX install paths to the ignored release state's `expectedPayloads` so
the Lemon Squeezy dry run also checks the pkg payload listing.

### HP-2: Create the GitHub Release (the URL the HP links to)

Use the candidate-bound release coordinator after A4/A5 and LS verification, with separate
authorization for that exact candidate:

```bash
node scripts/build_hypha.mjs --release --state release_state/hypha-release.json \
  --execute --publish-approved EXACT_CANDIDATE_ID
```

The coordinator uploads the PKG, ZIP, Windows EXE and required metadata/checksum sidecars into
an exact-commit draft. It downloads and hashes actual bytes before publishing the draft and
checks the final tag's commit. It does not replace mismatched existing assets or rebuild them.
HTTP 200 alone is not an artifact qualification gate. The public-user-path downloads are also
hashed before the HP update. See [the complete entry](../hypha_release_entry.md) for initialization.

### HP-3: Bump the website download links

HP keeps the stable `/downloads/kirin-hypha/macos` and `/downloads/kirin-hypha/windows`
entry routes. The release coordinator changes two data files and verifies the pages:

- `updates/hypha.json`: exact version/date/notes plus the official PKG/EXE URL, actual bytes and SHA-256
  from the frozen package facts. Missing, duplicated, malformed or different-version installer facts fail.
- `data/news.json`: one standard notice for the release, ahead of the earlier ones, which stay unchanged.
  A different notice for the same release stops for review.
- `hypha.html` and `ja/hypha.html`: checked, never rewritten. They keep the release tokens, the AAX format
  copy and the update guidance; a literal release number in them stops for review.

The source templates retain version/date/notes tokens; the HP build renders the central record. The HP
tests read the version, date and notices from the same records, so they need no per-release edit. A new
release must be dated after the current one and not after today in Tokyo, so a second release on the
same day (a same-day hotfix) stops at the HP preflight and needs a reviewed date decision. Before
signing, run the whole HP suite on a disposable checkout with the next version's values (see
`node --test scripts/ls_release/hypha_release_hp.test.mjs` for the update itself).
Do not replace its download routes with direct links or invent integrity values. The coordinator
refuses unrelated dirty changes, altered planned edits, an unreviewed downgrade or different
same-version integrity, and runs the HP tests before commit/push. After the standard deployment,
it verifies both rendered languages/date/notes, each exact302 redirect and no-store, and the
actual streamed bytes/hash through each public download route, plus deployment-source.

The website repository and deployment credentials are maintained separately from this public source repository. Update both language variants through that repository's documented release workflow.

### HP-4: Deploy the website

Use the website repository's authorized `scripts/deploy-production-clean.sh` workflow: clean
staged deployment, route/source verification, then production promotion and public verification.
The coordinator invokes that standard entry, never a direct repo-root `vercel --prod`.

HP publication reaches `RELEASED`; A7's public-installer/host smoke report is still required for
`RELEASE_COMPLETE`. A confirmed public acceptance failure enters `RELEASE_INCIDENT`, not a PASS.

**Order matters:** create the GitHub Release (HP-2) BEFORE deploying (HP-4) so the live page's link is not a 404.

## Windows VST3 Channel

The primary Windows package is `Kirin-Hypha-X.Y.Z-Windows-x64-Setup.exe`. It requires administrator
permission and installs PRE and POST as VST3 and AAX for all users, first removes the older
current-user PRE/POST copy of the Windows user who started it (as that user), and registers one product
uninstaller without owning the shared VST3 or AAX root. The VST3-only diagnostic installer installs for the current user by default and refuses
that scope while an all-users copy exists.

### WIN-1: CI build and signing

Run this repository's `.github/workflows/ci.yml` (no signing inputs; always unsigned). Record the green run ID
and its exact 40-character commit. Public source validation does not establish signed release readiness.

Formal signing uses a separately controlled environment holding credentials and any licensed SDK/PACE
inputs. Review the exact source and distribution scripts before authorizing that environment to execute
them. Verify the successful CI run belongs to the same source commit and includes all required jobs.
Build VST3 with the reviewed private unsigned producer on windows-latest and qualify that run
and its complete artifact before signing. Public CI binary uploads are not the formal producer.
Close Gate 1 of the distribution gate before dispatching Windows AAX signing or build_only.
Close Gate 2 before candidate signing. Keep credentials, account/administration identifiers,
machine topology and operator state outside this public repository. The AAX build/license/signing
boundary is documented in [the AAX guide](../aax_build_signing_entry.md).

The signing workflow verifies reviewed script hashes and pinned signing-tool/Inno Setup bytes.
Its candidate job signs these executable surfaces, bound to the same source commit:

- PRE VST3 PE binary
- POST VST3 PE binary
- generated uninstaller
- Setup EXE

Selected PRE/POST AAX is signed earlier by the AAX workflow with PACE and Authenticode and
verified on import. Transparency is checked before signing in the unsigned producer and public
CI. After signing, the candidate job runs pluginval on signed VST3 and the installer lifecycle;
it does not rerun transparency. Preserve unsigned and signed validation evidence separately.

Run [external validation](../windows_external_validation.md) against that exact signed installer, retain
the report and its SHA-256, and promote only after complete evidence. Candidate promotion must verify
hash/source/signature, update the installer JSON's validation, readiness and factory-origin
metadata, and add the three provenance records listed in WIN-2; never rebuild or re-sign
accepted executable bytes. Preserve the candidate's existing evidence and the complete delivery tree.
Keep pending evidence distinguishable from complete evidence.

Verify previous-public-version upgrade, same-version reinstall and isolated uninstall, installed payload
hashes, every signature, registry cleanup and unrelated VST3/AAX sentinels. AAX release evidence must
come from the same commit and accepted SDK/PACE boundary. An unsigned public-CI candidate is never a
substitute for `KirinHypha-Windows-signed-full` or for dedicated-host acceptance.

### WIN-2: Required artifacts

Retain the original `KirinHypha-Windows-signed-full` artifact ZIP and extract its complete tree
into the private release handoff directory. Its top-level distribution files are:

- `Kirin-Hypha-X.Y.Z-Windows-x64-Setup.exe`
- matching `.exe.sha256`
- matching `.exe.json`

For an AAX release it must additionally contain the matching
`Kirin-Hypha-X.Y.Z-Windows-x64-AAX.json` signed-provenance sidecar. A VST3-only release must not
claim AAX in the installer manifest.

The artifact also contains the complete `provenance/` subtree uploaded by the factory, including
retained unsigned producer/qualification evidence, Legal/source files, both role-specific link
maps, and promotion's original candidate manifest, artifact receipt and transition record.
These files are part of the handoff, not extra files to remove. Do not add, delete or rewrite
files in the extracted tree; keep new logs/reports elsewhere. The coordinator verifies the
original ZIP's API digest and compares its entire file set and each file's SHA-256 with this tree.
Use the release entry's selected public assets for publication; retaining the private factory
archive does not authorize publishing its complete provenance subtree.

The JSON must report signing `valid`, CI validation `passed`, external validation `complete`, the
tested installer's identical SHA-256, retained report SHA-256, signed-candidate workflow URL, and
`distribution.public_ready=true`. The one-script release set rejects any weaker state.

The `kirin-hypha-windows-vst3-ls-package` artifact is a fallback-only manual ZIP. Its schema is
`kirin-hypha-windows-vst3-fallback-artifact-v3`; neither complete external validation nor signed
embedded binaries promote the ZIP to the primary distribution.

## Phase 7: Report

Report:

- Local artifact name.
- Local byte size.
- Local SHA-512 and SHA-256.
- Local verification pass/fail.
- Lemon Squeezy post-upload pass/fail.
- Whether commit/push was performed.
