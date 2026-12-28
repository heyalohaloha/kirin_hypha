import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';

import { parseArgs as parseDryRunArgs } from './kirin_hypha_ls_dry_run.mjs';
import {
  artifactManifestFor,
  commitReceiptFor,
  localReleaseStateFor,
  parseArgs as parseWindowsArgs,
} from './build_kirin_hypha_windows_vst3_zip.mjs';
import { loadMacAaxBundleManifest } from './kirin_hypha_aax_bundles.mjs';
import { loadMacShipBundleManifest } from './kirin_hypha_ship_bundles.mjs';
import { verifyReadmeMedia } from './readme_media_contract.mjs';
import { anchorsOf, manualLinkProblems, publicManualFiles } from './readme_manual_contract.mjs';

const repoRoot = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');

function git(args, options = {}) {
  return execFileSync('git', args, { cwd: repoRoot, ...options });
}

function assertExactKeys(value, expected, label) {
  assert.deepEqual(Object.keys(value).sort(), [...expected].sort(), `${label} keys`);
}

function sha256File(filePath) {
  return createHash('sha256').update(fs.readFileSync(filePath)).digest('hex');
}

function filteredTreeDigest(commit, excludedPathPrefix) {
  const raw = git(['ls-tree', '-r', '-z', '--full-tree', commit]);
  const hash = createHash('sha256');
  let entryCount = 0;
  let recordStart = 0;

  for (let cursor = 0; cursor < raw.length; cursor += 1) {
    if (raw[cursor] !== 0) continue;
    const record = raw.subarray(recordStart, cursor);
    recordStart = cursor + 1;
    const tab = record.indexOf(0x09);
    assert.notEqual(tab, -1, 'git ls-tree record must contain a tab-delimited path');
    const recordPath = record.subarray(tab + 1).toString('utf8');
    if (recordPath.startsWith(excludedPathPrefix)) continue;
    hash.update(record);
    hash.update(Buffer.from([0]));
    entryCount += 1;
  }

  assert.equal(recordStart, raw.length, 'git ls-tree output must end with NUL');
  return { entryCount, value: hash.digest('hex') };
}

function verifyReleaseStateBoundary({ trackedPathBytes, ignoreProbePasses, publicHistory }) {
  if (trackedPathBytes !== 0) {
    throw new Error('release_state is tracked in the current source tree');
  }
  if (!ignoreProbePasses) {
    throw new Error('release_state ignore rule is missing');
  }
  if (publicHistory.trim() !== '') {
    throw new Error('release_state is reachable from public source history');
  }
}

test('release_state stays ignored and absent from public source history', () => {
  const trackedPathBytes = git(['ls-files', '-z', '--', 'release_state']).length;
  let ignoreProbePasses = true;
  try {
    git(['check-ignore', '-q', 'release_state/.contract-probe']);
  } catch {
    ignoreProbePasses = false;
  }

  // Deliberately exclude local refs/codex/* checkpoint trees and refs/stash.
  // HEAD, fetched origin branches, and tags are the source surfaces published by GitHub.
  const publicHistory = git(
    [
      'rev-list',
      '--full-history',
      'HEAD',
      '--tags',
      '--remotes=origin',
      '--',
      'release_state/',
    ],
    { encoding: 'utf8' },
  );
  verifyReleaseStateBoundary({ trackedPathBytes, ignoreProbePasses, publicHistory });
});

test('macOS ship manifest installs each VST3 under its executable name', () => {
  const manifest = loadMacShipBundleManifest({ root: repoRoot });
  assert.equal(manifest.bundles.length, 4);
  const vst3 = manifest.bundles.filter((bundle) => bundle.kind === 'vst3');
  assert.deepEqual(
    vst3.map((bundle) => path.basename(bundle.install_relative)),
    ['Kirin Hypha PRE.vst3', 'Kirin Hypha POST.vst3'],
  );
  assert.deepEqual(
    vst3.map((bundle) => bundle.executable_name),
    ['Kirin Hypha PRE', 'Kirin Hypha POST'],
  );
  assert.ok(vst3.every((bundle) => bundle.sourcePath.startsWith(manifest.defaultBuildRoot)));
});

// The role-first outer names shipped until 1.1.59 made PEER_MISSING permanent for the stopped
// measurement on macOS VST3 only: the PRE derives its POST from its own installed path.
test('every installed macOS PRE reaches its POST by the path rule of the product', (context) => {
  const endpoint = fs.readFileSync(path.join(repoRoot, 'juce_shell/src/signal/ProductEndpoint.cpp'), 'utf8');
  assert.match(endpoint, /own\.replace \("Kirin Hypha PRE", "Kirin Hypha POST"\)/);
  const bundles = [...loadMacShipBundleManifest({ root: repoRoot }).bundles, ...loadMacAaxBundleManifest({ root: repoRoot }).bundles];
  const binary = (role, extension) => {
    const found = bundles.filter((b) => b.role === role && path.extname(b.install_relative) === extension);
    assert.equal(found.length, 1, `${role} ${extension}`);
    return `/${found[0].install_relative}/Contents/MacOS/${found[0].executable_name}`;
  };
  for (const extension of ['.component', '.vst3', '.aaxplugin']) {
    assert.equal(binary('PRE', extension).replaceAll('Kirin Hypha PRE', 'Kirin Hypha POST'), binary('POST', extension));
  }
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'kirin-hypha-ship-names-'));
  context.after(() => fs.rmSync(root, { recursive: true, force: true }));
  const source = JSON.parse(fs.readFileSync(path.join(repoRoot, 'config/hypha_macos_ship_bundles.json'), 'utf8'));
  Object.assign(source.bundles[2], { install_relative: 'Library/Audio/Plug-Ins/VST3/PRE Kirin Hypha.vst3',
    archive_relative: 'VST3/PRE Kirin Hypha.vst3', legacy_install_relative: [] });
  fs.mkdirSync(path.join(root, 'config'), { recursive: true });
  fs.writeFileSync(path.join(root, 'config/hypha_macos_ship_bundles.json'), `${JSON.stringify(source)}\n`);
  assert.throws(() => loadMacShipBundleManifest({ root }), /installed bundle name must match executable_name/);
});

test('macOS ship manifest rejects a preinstall path outside approved plug-in folders', (context) => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'kirin-hypha-ship-manifest-'));
  context.after(() => fs.rmSync(root, { recursive: true, force: true }));
  const source = JSON.parse(fs.readFileSync(
    path.join(repoRoot, 'config/hypha_macos_ship_bundles.json'),
    'utf8',
  ));
  source.bundles[2].install_relative = '../../Library/unsafe/PRE Kirin Hypha.vst3';
  fs.mkdirSync(path.join(root, 'config'), { recursive: true });
  fs.writeFileSync(
    path.join(root, 'config/hypha_macos_ship_bundles.json'),
    `${JSON.stringify(source)}\n`,
  );

  assert.throws(
    () => loadMacShipBundleManifest({ root }),
    /must be a safe POSIX relative path/,
  );
});

test('macOS plug-in upgrades keep the user data folder outside the package removal scope', () => {
  const manifest = loadMacShipBundleManifest({ root: repoRoot });
  const entries = manifest.bundles.flatMap((bundle) =>
    [bundle.install_relative, ...bundle.legacy_install_relative]);
  assert.deepEqual(entries.sort(), [
    'Library/Audio/Plug-Ins/Components/Kirin Hypha POST.component',
    'Library/Audio/Plug-Ins/Components/Kirin Hypha PRE.component',
    'Library/Audio/Plug-Ins/VST3/Kirin Hypha POST.vst3',
    'Library/Audio/Plug-Ins/VST3/Kirin Hypha PRE.vst3',
    'Library/Audio/Plug-Ins/VST3/POST Kirin Hypha.vst3',
    'Library/Audio/Plug-Ins/VST3/PRE Kirin Hypha.vst3',
  ]);
  const read = (name) => fs.readFileSync(path.join(repoRoot, 'scripts/ls_release', name), 'utf8');
  assert.match(read('pkg_app_helper.mjs'),
    /installRelative: 'Library\/Application Support\/Kirin Hypha\/APP\/HyphaAppHelper\.app'/);
  const builder = read('build_kirin_hypha_pkg.mjs');
  const start = builder.indexOf('function writeRecoveryScripts(');
  const end = builder.indexOf('function sha512Base64(', start);
  assert.ok(start >= 0 && end > start);
  const preinstall = builder.slice(start, end);
  assert.match(preinstall, /packageBundles.flatMap/);
  assert.match(preinstall, /bundle.install_relative, \.\.\.bundle.legacy_install_relative/);
  assert.match(preinstall, /APP_HELPER.installRelative/);
  const recovery = read('pkg_recovery_scripts.mjs');
  assert.doesNotMatch(recovery, /Preferences|Documents|Kirin OS/);
  assert.match(recovery, /unknown path in transaction/);
  assert.match(recovery, /same|cross-volume move refused/);
});

test('release_state boundary rejects each reinsertion path', () => {
  const clean = { trackedPathBytes: 0, ignoreProbePasses: true, publicHistory: '' };
  assert.throws(
    () => verifyReleaseStateBoundary({ ...clean, trackedPathBytes: 1 }),
    /tracked in the current source tree/,
  );
  assert.throws(
    () => verifyReleaseStateBoundary({ ...clean, ignoreProbePasses: false }),
    /ignore rule is missing/,
  );
  assert.throws(
    () => verifyReleaseStateBoundary({ ...clean, publicHistory: '0123456789abcdef\n' }),
    /reachable from public source history/,
  );
});

test('README uses the verified current Hypha UI media', () => {
  verifyReadmeMedia(repoRoot);
});

test('README opens with current analysis, exact pairing, and supported Windows facts', () => {
  const readme = fs.readFileSync(path.join(repoRoot, 'README.md'), 'utf8');
  const designIndex = readme.indexOf('\n## Design\n');
  const entrance = readme.slice(0, designIndex);

  assert.ok(designIndex > 0, 'README must keep the technical Design contract after the entrance');
  assert.doesNotMatch(entrance, /^#{1,3}\s+New in\s+\d+\.\d+/im);
  assert.doesNotMatch(entrance, /\bDRUM\b/, 'the 1.1.60 entrance does not advertise the retired page');
  for (const name of ['vu.jpg', 'tour.gif', 'level.jpg', 'blind.jpg', 'ref_c.jpg', 'listen.jpg', 'freq.jpg']) {
    assert.match(entrance, new RegExp(`docs/media/readme/${name.replace('.', '\\.')}`));
  }
  assert.equal(
    entrance.match(/docs\/media\/readme\/[a-z_]+\.(?:jpg|gif)/)?.[0],
    'docs/media/readme/vu.jpg',
    'the shipping POST editor must be the first public product image',
  );
  assert.match(entrance, /choose that exact PRE under \*\*PRE connection\*\*/);
  assert.match(entrance, /Names are optional labels/);
  assert.match(readme, /The Windows 10\/11 x64 installer includes the PRE and POST VST3 plug-ins/);
  assert.match(readme, /If the release lists\s+an AAX Native variant, that installer also includes AAX PRE and POST and installs for all users/);
  assert.match(readme, /Only the VST3-only variant offers a current-user installation/);
  assert.match(readme, /Release qualification checks the exact included plug-ins and installer for real DAW use, same-version repair,\s+upgrade from the preceding public release and isolated uninstall/);
  assert.doesNotMatch(readme, /one signed installer EXE containing PRE and POST in VST3 and AAX/);
  assert.doesNotMatch(readme, /supported release is currently macOS-only/);
  assert.doesNotMatch(readme, /Windows validation candidate/);
  assert.doesNotMatch(readme, /External validation is pending/);
  assert.doesNotMatch(readme, /Pairing is by \*\*name\*\*/);
});

test('README states the product facts first and links every manual page', () => {
  const readme = fs.readFileSync(path.join(repoRoot, 'README.md'), 'utf8');
  const glance = readme.indexOf('\n## At a glance\n');
  assert.ok(glance > 0 && glance < readme.indexOf('\n## Start in under a minute\n'), 'facts precede the guides');
  assert.ok(readme.slice(0, glance).split('\n').length < 30, 'facts start within the first lines');
  const facts = readme.slice(glance, readme.indexOf('\n<table>', glance));
  for (const row of [
    /\| Price \| Free \|/,
    /\| License \| GPLv3 /,
    /\| Latest release \| \[Current public release\]\(https:\/\/github\.com\/heyalohaloha\/kirin_hypha\/releases\/latest\) · \[Changelog\]\(CHANGELOG\.md\) \|/,
    /\| macOS \| macOS 12 or later, Universal \(Apple Silicon and Intel\): AU and VST3\. Check the release notes for signed AAX Native availability\./,
    /\| Windows \| Windows 10 or 11, x64: VST3\. Check the release notes for signed AAX Native availability\./,
    /\| DAWs \| /,
    /\| Kirin OS \| Not required for Watch or local comparison\. Reference needs a Kirin OS license /,
  ]) assert.match(facts, row);
  assert.match(facts, /PRE Kirin Hypha {2}→ {2}your processors {2}→ {2}POST Kirin Hypha/);

  const pages = publicManualFiles(repoRoot).slice(1);
  assert.ok(pages.length > 0, 'docs/manual has pages');
  for (const { relative, text } of pages) {
    assert.ok(readme.includes(`](${relative})`), `README links ${relative}`);
    const [title, blank, summary] = text.split('\n');
    assert.match(title, /^# \S/, `${relative} starts with its title`);
    assert.equal(blank, '', `${relative} title spacing`);
    assert.match(summary, /^[^#\s]/, `${relative} opens with a summary`);
  }
});

test('README keeps the anchors other pages may link, including moved sections', () => {
  const anchors = anchorsOf(fs.readFileSync(path.join(repoRoot, 'README.md'), 'utf8'));
  for (const anchor of [
    'download', 'optional-update-information', 'requirements', 'license', 'acknowledgements',
    'start-in-under-a-minute', 'what-you-can-do', 'modes', 'design', 'the-full-manual',
    'building-from-source', 'screen-language', 'keys', 'channel-scope', 'observation-domains',
    'what-it-measures', 'installation', 'sandbox--privacy-audio-unit', 'pairing-pre-and-post',
    'reference-from-kirin-os', 'live-prepost-compare', 'reaper-listen-timing',
    'ab-hardware-and-plug-in-comparison', 'local-prepost-blind-compare', 'watch-mode',
    'record-mode-kirin-os-required', 'kirin-os-ecosystem', 'maintainer-release-packaging',
  ]) assert.ok(anchors.has(anchor), `README anchor #${anchor}`);
});

test('README and docs/manual links and anchors resolve', () => {
  assert.deepEqual(manualLinkProblems(repoRoot), []);
  const broken = [{
    relative: 'README.md',
    text: '[a](#nowhere) [b](docs/manual/missing.md) [c](docs/manual/design.md#nowhere)\n```\n[d](#code)\n```\n',
  }, { relative: 'docs/manual/design.md', text: '# Design and channel scope\n' }];
  assert.deepEqual(manualLinkProblems(repoRoot, broken), [
    'README.md:1 #nowhere: missing anchor',
    'README.md:1 docs/manual/missing.md: missing file',
    'README.md:1 docs/manual/design.md#nowhere: missing anchor',
  ]);
});

test('README points to published Latest without asserting a pending source version is available', () => {
  const readme = fs.readFileSync(path.join(repoRoot, 'README.md'), 'utf8');
  const publicSections = ['Download', 'Update information', '更新情報'].map(name => {
    const heading = '## ' + name + '\n';
    const start = readme.indexOf(heading);
    assert.ok(start >= 0, 'missing heading: ' + name);
    const rest = readme.slice(start + heading.length);
    return rest.split(/\n## /, 1)[0];
  });
  for (const section of publicSections) {
    assert.match(section, /\]\(https:\/\/github\.com\/heyalohaloha\/kirin_hypha\/releases\/latest\)/);
    assert.doesNotMatch(section, /releases\/(?:download\/v|tag\/v|latest\/download\/)/);
    assert.doesNotMatch(section, /Kirin-Hypha-\d+\.\d+\.\d+-(?:macOS|Windows)/);
  }
  assert.doesNotMatch(readme, /(?:Download|Update information in|Hypha) \d+\.\d+\.\d+(?:<\/b>| is available|\r?$)/m);
  assert.match(publicSections[0], /included INSTALL\.txt identifies its version/);
  assert.match(publicSections[0], /companion manifest and checksums to verify the ZIP and source commit/);
});

test('published release commit rewrites retain verifiable immutable provenance', () => {
  const mapPath = path.join(repoRoot, 'docs', 'release_commit_map.json');
  const provenance = JSON.parse(fs.readFileSync(mapPath, 'utf8'));

  assertExactKeys(provenance, ['schema', 'schema_version', 'releases'], 'provenance');
  assert.equal(provenance.schema, 'kirin-hypha-release-commit-map-v1');
  assert.equal(provenance.schema_version, 1);
  assert.ok(Array.isArray(provenance.releases));
  assert.ok(provenance.releases.length > 0);

  const releaseKeys = new Set();
  for (const release of provenance.releases) {
    assert.match(release.tag, /^v\d+\.\d+\.\d+$/);
    assert.match(release.build, /^B-\d+$/);
    assert.match(release.published_artifact_commit, /^[0-9a-f]{40}$/);
    assert.match(release.current_public_commit, /^[0-9a-f]{40}$/);
    assert.notEqual(release.published_artifact_commit, release.current_public_commit);
    assert.equal(release.rewrite.removed_path, 'release_state/');
    assert.equal(release.verification.result, 'tree-identical');
    assert.match(release.verification.scope, /except release_state\//);
    assertExactKeys(
      release,
      [
        'tag',
        'build',
        'published_artifact_commit',
        'current_public_commit',
        'rewrite',
        'verification',
      ],
      `${release.tag} release`,
    );
    assertExactKeys(release.rewrite, ['date', 'reason', 'removed_path'], `${release.tag} rewrite`);
    assertExactKeys(
      release.verification,
      ['scope', 'result', 'verified_at', 'tree_digest'],
      `${release.tag} verification`,
    );
    assertExactKeys(
      release.verification.tree_digest,
      ['algorithm', 'record_format', 'excluded_path_prefix', 'entry_count', 'value'],
      `${release.tag} tree digest`,
    );
    assert.equal(release.verification.tree_digest.algorithm, 'sha256');
    assert.equal(release.verification.tree_digest.record_format, 'git-ls-tree-r-z-v1');
    assert.equal(
      release.verification.tree_digest.excluded_path_prefix,
      release.rewrite.removed_path,
    );
    assert.match(release.verification.tree_digest.value, /^[0-9a-f]{64}$/);

    const key = `${release.tag}:${release.build}`;
    assert.equal(releaseKeys.has(key), false, `duplicate release provenance entry: ${key}`);
    releaseKeys.add(key);

    const taggedCommit = git(['rev-list', '-n', '1', release.tag], { encoding: 'utf8' }).trim();
    assert.equal(taggedCommit, release.current_public_commit, `${release.tag} commit`);
    const actualDigest = filteredTreeDigest(
      release.current_public_commit,
      release.verification.tree_digest.excluded_path_prefix,
    );
    assert.deepEqual(
      actualDigest,
      {
        entryCount: release.verification.tree_digest.entry_count,
        value: release.verification.tree_digest.value,
      },
      `${release.tag} filtered tree digest`,
    );

    // The original artifact commit may be intentionally unreachable after a
    // public-history rewrite. When the object is present in an audit clone,
    // verify both sides of the recorded equivalence instead of only the tag side.
    let publishedCommitAvailable = true;
    try {
      git(['cat-file', '-e', `${release.published_artifact_commit}^{commit}`]);
    } catch {
      publishedCommitAvailable = false;
    }
    if (publishedCommitAvailable) {
      assert.deepEqual(
        filteredTreeDigest(
          release.published_artifact_commit,
          release.verification.tree_digest.excluded_path_prefix,
        ),
        actualDigest,
        `${release.tag} published/current filtered trees`,
      );
    }
  }

  const release = provenance.releases.find((entry) => entry.tag === 'v1.1.34');
  assert.ok(release, 'v1.1.34 provenance entry');
  assert.equal(release.build, 'B-444');
  assert.equal(
    release.published_artifact_commit,
    'ec2121e97789bf3859f72623a1053a0f506251ee',
  );
  assert.equal(release.current_public_commit, 'eb99f1ad17e54dc32b8ad959e1798193b6f39d1b');
});

test('LS dry run requires an explicit local state path', () => {
  assert.throws(() => parseDryRunArgs([]), /--state is required/);
  assert.equal(parseDryRunArgs(['--help']).help, true);
  assert.equal(parseDryRunArgs(['--state', 'release_state/local.state.json']).state, 'release_state/local.state.json');
});


test('Windows fallback ZIP manifest excludes operator workflow state', (context) => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'kirin-hypha-release-metadata-'));
  context.after(() => fs.rmSync(root, { recursive: true, force: true }));

  const packageRoot = path.join(root, 'package');
  const zipPath = path.join(root, 'artifact.zip');
  const bundles = ['PRE', 'POST'].map((role) => {
    const fileName = `Kirin Hypha ${role}.vst3`;
    const binary = path.join(packageRoot, fileName, 'Contents', 'x86_64-win', fileName);
    fs.mkdirSync(path.dirname(binary), { recursive: true });
    fs.writeFileSync(binary, `${role} fixture`);
    return { label: `${role} VST3`, fileName };
  });
  fs.writeFileSync(zipPath, 'zip fixture');

  const privateState = { operator: { name: 'fixture-reviewer' } };
  const opts = {
    ...privateState,
    releaseKind: 'ls',
    externalValidation: 'complete',
    payloadSigning: 'signed',
    artifactName: 'kirin-hypha-windows-vst3',
    runUrl: 'https://github.com/example/project/actions/runs/1',
    commit: '0123456789abcdef',
    bNumber: 'B-000',
  };
  const manifest = artifactManifestFor(opts, 'Kirin-Hypha-test', zipPath, packageRoot, bundles);
  const publicJson = JSON.stringify(manifest);
  assert.ok(!publicJson.includes(privateState.operator.name), 'public manifest must exclude private attribution');

  assertExactKeys(
    manifest,
    [
      'schema',
      'schema_version',
      'product',
      'generated_at',
      'purpose',
      'known_limitations',
      'package',
      'binary_artifact',
      'external_validation',
      'contents',
      'validation',
    ],
    'Windows public manifest',
  );
  assertExactKeys(manifest.product, ['name', 'version'], 'Windows public product');
  assertExactKeys(
    manifest.package,
    [
      'name',
      'path',
      'size_bytes',
      'sha256',
      'format',
      'contains_top_level_folder',
      'distribution_role',
      'payload_signing',
    ],
    'Windows public package',
  );
  assertExactKeys(
    manifest.binary_artifact,
    [
      'source',
      'artifact_name',
      'run_url',
      'commit',
      'b_number',
      'ci_result',
      'windows_job',
      'windows_job_gates',
    ],
    'Windows public binary artifact',
  );
  assertExactKeys(
    manifest.external_validation,
    ['status', 'note'],
    'Windows public external validation',
  );
  assertExactKeys(
    manifest.validation,
    ['local_zip_test', 'local_sha256_file', 'binaries'],
    'Windows public validation',
  );
  for (const content of manifest.contents) {
    assertExactKeys(content, ['path', 'sha256'], `Windows public content ${content.path}`);
  }
  for (const binary of manifest.validation.binaries) {
    assertExactKeys(binary, ['label', 'path', 'sha256'], `Windows public binary ${binary.label}`);
  }
  assert.equal(manifest.schema, 'kirin-hypha-windows-vst3-fallback-artifact-v3');
  assert.equal(manifest.schema_version, 3);
  assert.equal(manifest.external_validation.status, 'complete');
  assert.equal(manifest.package.name, 'Kirin-Hypha-test.zip');
  assert.equal(manifest.binary_artifact.commit, opts.commit);
  assert.deepEqual(manifest.binary_artifact.windows_job_gates, [
    'Build kirin_hypha_ffi staticlib (MSVC)',
    'Validate two-slot continuous Analysis contract',
    'Windows preflight gate',
    'Apply tracked JUCE patches',
    'Configure JUCE VST3 shell (Windows)',
    'Validate Windows UI render contract',
    'Build JUCE VST3 shell (Windows)',
    'Validate Windows VST3 audio transparency',
    'Verify Windows VST3 artifacts',
    'Upload Windows VST3 artifacts',
    'Validate Windows VST3 with pluginval',
    'Build Windows installer and sign all executable surfaces',
    'Verify Windows installer install, same-version reinstall, signatures, and uninstall',
    'Upload primary Windows installer',
    'Package fallback Windows VST3 ZIP',
    'Upload fallback Windows VST3 ZIP',
  ]);
  const receipt = commitReceiptFor(opts);
  assert.match(receipt, /CI gates: Analysis contract, UI render, exact audio transparency,/);
  assert.match(receipt, /layout verify, pluginval strictness 5, artifact packaging/);
  assert.match(receipt, /External validation: complete/);
  assert.doesNotMatch(
    publicJson,
    /lsUpload|ls_upload|releaseStatus|release_status|productId|variantId|productAdminUrl|storeName|expectedFilesCount|operator/,
  );
  assert.equal(manifest.contents.length, 2);

  const localState = localReleaseStateFor(opts, manifest);
  assert.equal(localState.lsUpload, 'skip_primary_installer_required');
  assert.equal(localState.artifact, manifest);

  const pendingOpts = { ...opts, externalValidation: 'pending' };
  const pendingManifest = artifactManifestFor(
    pendingOpts,
    'Kirin-Hypha-test-pending',
    zipPath,
    packageRoot,
    bundles,
  );
  const pendingState = localReleaseStateFor(pendingOpts, pendingManifest);
  assert.equal(pendingState.lsUpload, 'skip_primary_installer_required');
  assert.equal(pendingState.artifact.external_validation.status, 'pending');
  assert.throws(
    () => localReleaseStateFor(opts, pendingManifest),
    /artifact validation does not match release state/,
  );
  assert.throws(
    () => localReleaseStateFor({ ...opts, releaseKind: 'beta' }, manifest),
    /artifact purpose does not match release kind/,
  );
  assert.throws(
    () => localReleaseStateFor(
      { ...opts, externalValidation: 'unknown' },
      { ...manifest, external_validation: { status: 'unknown' } },
    ),
    /unsupported artifact validation state/,
  );
});

test('Windows package arguments reject unsupported validation states', () => {
  assert.throws(
    () => parseWindowsArgs(['--external-validation', 'reported_complete_by_operator']),
    /must be complete or pending/,
  );
  assert.throws(
    () => parseWindowsArgs(['--payload-signing', 'targeted']),
    /must be signed or unsigned/,
  );
});
