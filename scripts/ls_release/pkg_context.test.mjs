import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync, spawnSync } from 'node:child_process';
import test from 'node:test';
import { pkgRecoveryContext } from './pkg_release_recovery.mjs';
import { readReleaseSourceIdentity } from './release_source_identity.mjs';
import { digest } from './hypha_release_contract.mjs';

test('producer read-only context agrees with the frozen coordinator, including canonical paths', t => {
  const sourceRoot = path.resolve(import.meta.dirname, '../..');
  const temporary = fs.mkdtempSync(path.join(fs.realpathSync(os.tmpdir()), 'hypha-pkg-context-'));
  t.after(() => fs.rmSync(temporary, { recursive: true, force: true }));
  // An isolated test snapshot has a synthetic commit subject, not release
  // evidence. Test the real producer against a private numbered fixture instead
  // of teaching the real release guard to accept that snapshot.
  const root = path.join(temporary, 'numbered-source');
  const copy = relative => {
    const target = path.join(root, relative);
    fs.mkdirSync(path.dirname(target), { recursive: true });
    fs.copyFileSync(path.join(sourceRoot, relative), target);
  };
  const modules = {
    acceptance: ['collect_records', 'reaper_capture_binding', 'reaper_operation_log', 'reaper_private_file',
      'reaper_record_quality', 'reaper_run'],
    ls_release: ['aax_bundle_verify', 'aax_notarization_receipt', 'aax_submission_archive', 'build_kirin_hypha_pkg',
      'hypha_release_contract', 'hypha_release_criteria', 'hypha_release_light_evidence', 'hypha_release_light_policy',
      'kirin_hypha_aax_bundles', 'kirin_hypha_ship_bundles', 'pkg_app_helper', 'pkg_component_plist', 'pkg_payload_modes', 'pkg_release_recovery',
      'pkg_staple', 'pkg_staple_bytes', 'release_scope', 'release_source_identity', 'release_stages'],
    provenance: ['asset_gate', 'legal_delivery'],
    updates: ['update_binary_slices', 'update_key_binding'],
  };
  for (const [directory, names] of Object.entries(modules)) {
    for (const name of names) copy(`scripts/${directory}/${name}.mjs`);
  }
  copy('config/hypha_macos_ship_bundles.json');
  copy('config/hypha_macos_aax_bundles.json');
  const version = '1.2.3';
  fs.mkdirSync(path.join(root, 'crates/hypha_pre'), { recursive: true });
  fs.writeFileSync(path.join(root, 'crates/hypha_pre/Cargo.toml'), `[package]\nversion = "${version}"\n`);
  const git = (...args) => execFileSync('git', [
    '-c', 'user.name=Fixture', '-c', 'user.email=fixture@example.invalid', '-c', 'commit.gpgsign=false', '-c', 'core.hooksPath=/dev/null', ...args,
  ], { cwd: root, stdio: 'pipe' });
  git('init', '-q');
  git('add', '--', '.');
  git('commit', '-qm', '[B-991] package context fixture');
  const output = path.join(temporary, 'output'); fs.mkdirSync(output);
  const alias = path.join(temporary, 'alias'); fs.symlinkSync(output, alias);
  const hostsReport = 'release_state/context-fixture/hosts.json', binding = 'c'.repeat(64);
  const receipt = path.join(root, 'release_state/context-fixture/pkg-staple/receipt.json');
  const readProducer = () => spawnSync(process.execPath, ['scripts/ls_release/build_kirin_hypha_pkg.mjs', '--with-aax', '--print-staple-context'], {
    cwd: root, encoding: 'utf8', env: { ...process.env, KIRIN_RELEASE_DIR: alias, KIRIN_PKG_STAPLE_STATE: receipt,
      KIRIN_PKG_STAPLE_BINDING: binding, KIRIN_SKIP_PKG_SIGN: '0', KIRIN_SKIP_PKG_NOTARIZE: '0', KIRIN_HYPHA_UPDATE_PUBLIC_KEY: '' },
  });
  const result = readProducer();
  assert.equal(result.status, 0, result.stderr);
  const producer = JSON.parse(result.stdout);
  const source = readReleaseSourceIdentity({ root });
  assert.equal(source.bNumber, 'B-991');
  assert.deepEqual(producer.identity.source, { commit: source.commit, bNumber: source.bNumber });
  // The coordinator's ordinary output root is fixed. Compare that same root via a symlinked checkout fixture.
  const checkout = path.join(temporary, 'checkout'); fs.mkdirSync(path.join(checkout, 'dist'), { recursive: true });
  fs.symlinkSync(output, path.join(checkout, 'dist/LS_UPLOAD'));
  const coordinator = pkgRecoveryContext({ root: checkout, freeze: { sha256: binding },
    candidate: { ...source, version }, inputs: { hostsReport, updatePublicKey: '' } });
  const projection = context => ({ packagePath: context.packagePath, binding: context.binding, identity: context.identity });
  assert.equal(digest(projection(producer)), digest(projection(coordinator)));
  for (const field of ['version', 'aaxIncluded', 'updatePublicKey']) {
    const changed = structuredClone(producer); changed.identity[field] = `changed-${field}`;
    assert.notEqual(digest(projection(changed)), digest(projection(coordinator)));
  }
  // A non-numbered commit with a different tree is still rejected, and the
  // context action has not created either a receipt or a package.
  fs.writeFileSync(path.join(root, 'non-identical-tree-fixture'), 'distinct');
  git('add', '--', 'non-identical-tree-fixture');
  git('commit', '-qm', 'numberless non-identical fixture');
  const refused = readProducer();
  assert.notEqual(refused.status, 0);
  assert.match(refused.stderr, /release commit subject has no B number and no identical-tree numbered commit/);
  assert.equal(fs.existsSync(receipt), false);
  assert.equal(fs.readdirSync(output).length, 0);
});

test('unsigned smoke can repeat without touching a signed receipt; signed output still refuses replacement', async t => {
  const { requireFreshPackage } = await import('./pkg_release_recovery.mjs');
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'hypha-pkg-smoke-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  const context = { packagePath: path.join(root, 'fixture-UNSIGNED-DO-NOT-UPLOAD.pkg'), statePath: path.join(root, 'signed-receipt.json') };
  fs.writeFileSync(context.statePath, 'signed receipt preserved');
  for (let attempt = 0; attempt < 2; attempt++) {
    requireFreshPackage(context, { unsignedSmoke: true }); fs.writeFileSync(context.packagePath, 'unsigned fixture');
  }
  assert.equal(fs.readFileSync(context.statePath, 'utf8'), 'signed receipt preserved');
  assert.throws(() => requireFreshPackage(context));
  assert.throws(() => requireFreshPackage({ ...context, packagePath: path.join(root, 'signed.pkg') }, { unsignedSmoke: true }));
});
