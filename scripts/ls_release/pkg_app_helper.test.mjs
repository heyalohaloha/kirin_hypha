import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { APP_HELPER, stageAppHelper, verifyAppHelper, verifyExpandedAppHelper, macAppPayloadIdentity, verifyMacAppPayloadIdentity } from './pkg_app_helper.mjs';

const version = '1.1.60';
const validInfo = {
  CFBundleIdentifier: APP_HELPER.bundleId,
  CFBundleExecutable: APP_HELPER.executable,
  CFBundleVersion: version,
  CFBundleShortVersionString: version,
  NSAudioCaptureUsageDescription: 'Local test fixture only.',
  KirinHyphaProductControlProtocol: 3,
};

function fresh(t) {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'hypha-app-helper-contract-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  return root;
}

function writeFixture(bundle, info = validInfo) {
  const contents = path.join(bundle, 'Contents');
  fs.mkdirSync(path.join(contents, 'MacOS'), { recursive: true });
  fs.writeFileSync(path.join(contents, 'Info.plist'), JSON.stringify(info));
  fs.writeFileSync(path.join(contents, 'MacOS', APP_HELPER.executable), 'mock', { mode: 0o755 });
}

function mockTool(protocolType = 'integer') {
  return (command, args) => {
    if (command === 'plutil') {
      if (args[0] === '-type') return protocolType;
      return fs.readFileSync(args.at(-1), 'utf8');
    }
    if (command === 'lipo') return 'x86_64 arm64';
    if (command === 'ditto') return fs.cpSync(args[0], args[1], { recursive: true });
    throw new Error('Unexpected mock command: ' + command);
  };
}

test('staged helper preserves the system destination and version identity', (t) => {
  const root = fresh(t);
  const build = path.join(root, 'build');
  const payload = path.join(root, 'expanded', 'Payload');
  writeFixture(path.join(build, APP_HELPER.sourceRelative));
  assert.equal(stageAppHelper(build, payload, version, mockTool(), { universal: true }), APP_HELPER.installRelative);
  const target = path.join(payload, APP_HELPER.installRelative);
  assert.equal(verifyExpandedAppHelper(path.join(root, 'expanded'), version, mockTool()), target);
  assert.throws(() => stageAppHelper(build, payload, version, mockTool()), /already exists/);
});

test('missing consent text, missing or non-integer protocol, and wrong version are refused', (t) => {
  const root = fresh(t);
  const cases = [
    [{ ...validInfo, NSAudioCaptureUsageDescription: ' ' }, 'integer'],
    [{ ...validInfo, KirinHyphaProductControlProtocol: undefined }, 'integer'],
    [{ ...validInfo, KirinHyphaProductControlProtocol: 2 }, 'integer'],
    [validInfo, 'float'],
    [{ ...validInfo, CFBundleVersion: '1.1.59' }, 'integer'],
  ];
  for (const [index, [info, type]] of cases.entries()) {
    const bundle = path.join(root, String(index), 'HyphaAppHelper.app');
    writeFixture(bundle, info);
    assert.throws(() => verifyAppHelper(bundle, version, mockTool(type)), /mismatch|plist integer/);
  }
});

test('an additional copy or writable system bundle is refused', (t) => {
  const root = fresh(t);
  const bundle = path.join(root, APP_HELPER.installRelative);
  writeFixture(bundle);
  fs.chmodSync(bundle, 0o775);
  assert.throws(() => verifyExpandedAppHelper(root, version, mockTool()), /writable/);
  fs.chmodSync(bundle, 0o755);
  writeFixture(path.join(root, 'unexpected', APP_HELPER.executable + '.app'));
  assert.throws(() => verifyExpandedAppHelper(root, version, mockTool()), /exactly one/);
});

test('same-version POST/helper substitutions fail byte binding of staged and expanded payload', (t) => {
  const root = fresh(t);
  const staged = path.join(root, 'staged');
  const expanded = path.join(root, 'expanded');
  const specs = ['au', 'vst3', 'aax'].map(kind => ({
    role: 'POST', kind, install_relative: 'Library/Plugins/post-' + kind, executable_name: 'POST'
  }));
  for (const payload of [staged, expanded]) {
    for (const spec of specs) {
      const dir = path.join(payload, spec.install_relative, 'Contents', 'MacOS');
      fs.mkdirSync(dir, { recursive: true });
      fs.writeFileSync(path.join(dir, 'POST'), 'post-' + spec.kind);
    }
    writeFixture(path.join(payload, APP_HELPER.installRelative));
  }
  const trusted = macAppPayloadIdentity(staged, specs);
  assert.deepEqual(verifyMacAppPayloadIdentity(expanded, specs, trusted), trusted);
  const changed = path.join(expanded, APP_HELPER.installRelative, 'Contents', 'MacOS', APP_HELPER.executable);
  fs.writeFileSync(changed, 'different helper with unchanged Info.plist');
  assert.throws(() => verifyMacAppPayloadIdentity(expanded, specs, trusted), /differs from the staged package/);
  fs.writeFileSync(changed, 'mock');
  fs.writeFileSync(path.join(expanded, specs[1].install_relative, 'Contents', 'MacOS', 'POST'), 'older POST');
  assert.throws(() => verifyMacAppPayloadIdentity(expanded, specs, trusted), /differs from the staged package/);
});
