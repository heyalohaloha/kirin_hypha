import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { readHyphaPackageVersion } from './hypha_package_version.mjs';
import { currentReleaseIdentity } from './build_kirin_hypha_release_set.mjs';
import { artifactPaths } from './hypha_release_local.mjs';
import { VERSION as installerVersion } from '../windows/build-installer.mjs';

const root = fileURLToPath(new URL('../..', import.meta.url));
const cargo = role => `crates/${role}/Cargo.toml`;

function fixture(t) {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'hypha-package-version-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  const put = (rel, content) => {
    const file = path.join(root, rel);
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, content);
  };
  const manifest = (role, version, newline = '\n') => put(cargo(role),
    [`[package]`, `name = "${role}"`, `version = "${version}"`, '[dependencies.something]', 'version = "0.0.2"'].join(newline));
  const lock = (pre, post, extra = '') => put('Cargo.lock', 'version = 4\n' +
    `\n[[package]]\nname = "hypha_pre"\nversion = "${pre}"\n` +
    `\n[[package]]\nname = "hypha_post"\nversion = "${post}"\n` + extra);
  manifest('hypha_pre', '1.1.60');
  manifest('hypha_post', '1.1.60', '\r\n');
  lock('1.1.60', '1.1.60');
  return { root, put, manifest, lock };
}

test('normal pinned package names and sidecar names use one PRE/POST version', () => {
  const version = readHyphaPackageVersion(root);
  assert.equal(version, installerVersion);
  const paths = artifactPaths({ root, candidate: { version }, inputs: { windowsInstallerDir: 'isolated-facts-only' } });
  assert.deepEqual(paths.map(file => path.basename(file)), [
    `Kirin-Hypha-${version}-macOS-Universal.pkg`,
    `Kirin-Hypha-${version}-macOS-Universal.pkg.sha256`,
    `Kirin-Hypha-${version}-macOS-Universal.pkg.json`,
    `Kirin-Hypha-${version}-macOS-Universal.zip`,
    `Kirin-Hypha-${version}-macOS-Universal.zip.sha256`,
    'release-manifest.json',
    `Kirin-Hypha-${version}-Windows-x64-Setup.exe`,
    `Kirin-Hypha-${version}-Windows-x64-Setup.exe.sha256`,
    `Kirin-Hypha-${version}-Windows-x64-Setup.exe.json`,
    `Kirin-Hypha-${version}-Windows-x64-AAX.json`,
  ]);
});

test('PRE/POST+local lock must agree; dependency and unrelated registry versions do not count', t => {
  const f = fixture(t);
  assert.equal(readHyphaPackageVersion(f.root), '1.1.60');
  f.lock('1.1.60', '1.1.60', '\n[[package]]\nname = "hypha_post"\nversion = "0.1.0"\nsource = "registry+https://example.invalid"\n');
  assert.equal(readHyphaPackageVersion(f.root), '1.1.60');
  f.manifest('hypha_post', '1.1.59');
  assert.throws(() => readHyphaPackageVersion(f.root), /PRE 1\.1\.60, POST 1\.1\.59/);
  f.manifest('hypha_post', '1.1.60');
  f.lock('1.1.59', '1.1.60');
  assert.throws(() => readHyphaPackageVersion(f.root), /Cargo\.lock hypha_pre/);
  f.lock('1.1.60', '1.1.59');
  assert.throws(() => readHyphaPackageVersion(f.root), /Cargo\.lock hypha_post/);
  f.lock('1.1.60', '1.1.60');
  f.put(cargo('hypha_post'), '[package]\nname = "hypha_post"\n[dependencies.some]\nversion = "1.1.60"\n');
  assert.throws(() => readHyphaPackageVersion(f.root), /hypha_post\/Cargo\.toml \[package\]/);
});

test('release-set identity rejects drift before packaging and leaves package creation untouched', t => {
  const f = fixture(t);
  const git = argv => execFileSync('git', argv, { cwd: f.root, stdio: 'pipe' });
  git(['init']); git(['config', 'user.name', 'Fixture']);
  git(['config', 'user.email', 'fixture@example.invalid']);
  git(['add', '.']); git(['commit', '-m', '[B-100] version test fixture']);
  assert.equal(currentReleaseIdentity({ root: f.root }).version, '1.1.60');
  f.manifest('hypha_post', '1.1.59');
  assert.throws(() => currentReleaseIdentity({ root: f.root }), /PRE 1\.1\.60, POST 1\.1\.59/);
  assert.ok(!fs.existsSync(path.join(f.root, 'dist')));
});

test('help identifies Mac PKG vs recovery ZIP and no LS for 1.1.60; never starts a package', () => {
  const runHelp = (script, args) => execFileSync(process.execPath, [script, ...args], { cwd: root, encoding: 'utf8' });
  assert.match(runHelp('scripts/build_hypha.mjs', ['--release', '--help']), /1\.1\.60 uses HP and GitHub Release,\s*without LS/);
  assert.match(runHelp('scripts/ls_release/build_kirin_hypha_release_set.mjs', ['--help']), /recovery ZIP.*PKG is the normal HP/);
  assert.match(runHelp('scripts/ls_release/build_kirin_hypha_pkg.mjs', ['--with-aax', '--help']), /Usage:/);
  assert.match(runHelp('scripts/windows/build-installer.mjs', ['--help']), /Build the Kirin Hypha Windows installer/);
});
test('packaging reader refuses inconsistent package names, duplicates and malformed manifest declarations',t=>{
 const f=fixture(t);
 f.put(cargo('hypha_pre'),'[package]\nname = "hypha_post"\nversion = "1.1.60"\n');
 assert.throws(()=>readHyphaPackageVersion(f.root),/package name/);
 f.manifest('hypha_pre','1.1.60');
 f.put(cargo('hypha_post'),'[package]\nname = "hypha_post"\nversion = "1.1.60"\nversion = "1.1.61"\n');
 assert.throws(()=>readHyphaPackageVersion(f.root),/package version/);
 f.manifest('hypha_post','1.1.60');
 f.put(cargo('hypha_pre'),'[package]\nname = "hypha_pre"\nname = "hypha_post"\nversion = "1.1.60"\n');
 assert.throws(()=>readHyphaPackageVersion(f.root),/package name/);
});
