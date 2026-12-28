import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import childProcess from 'node:child_process';
import { pinBundles, writePinnedComponentPlist } from './pkg_component_plist.mjs';

test('every bundle in the package is pinned to its install path', () => {
  const pinned = pinBundles([
    { RootRelativeBundlePath: 'Library/Audio/Plug-Ins/Components/Kirin Hypha POST.component', BundleIsRelocatable: true },
    { RootRelativeBundlePath: 'Library/Application Support/Kirin Hypha/APP/HyphaAppHelper.app', BundleIsRelocatable: true },
  ]);
  assert.equal(pinned.length, 2);
  assert.ok(pinned.every((entry) => entry.BundleIsRelocatable === false));
  assert.equal(pinned[1].RootRelativeBundlePath, 'Library/Application Support/Kirin Hypha/APP/HyphaAppHelper.app');
});

test('an empty analysis is an error, not a silently relocatable package', () => {
  assert.throws(() => pinBundles([]), /no bundle to pin/);
});

test('the release package build passes the pinned plist to pkgbuild', () => {
  const source = fs.readFileSync(new URL('./build_kirin_hypha_pkg.mjs', import.meta.url), 'utf8');
  assert.match(source, /writePinnedComponentPlist\(run, payloadRoot, /);
  assert.match(source, /'--component-plist', componentPlist/);
});

test('pkgbuild analysis of a real bundle is rewritten as not relocatable', { skip: process.platform !== 'darwin' }, () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'pin-'));
  const app = path.join(dir, 'root', 'Pinned.app', 'Contents');
  fs.mkdirSync(app, { recursive: true });
  fs.writeFileSync(path.join(app, 'Info.plist'), '<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><dict><key>CFBundleIdentifier</key><string>test.pinned</string></dict></plist>');
  const run = (command, args, options = {}) => {
    const result = childProcess.spawnSync(command, args, { encoding: 'utf8', stdio: options.capture ? ['ignore', 'pipe', 'pipe'] : 'ignore' });
    assert.equal(result.status, 0, `${command} ${args.join(' ')}`);
    return result.stdout || '';
  };
  const plist = writePinnedComponentPlist(run, path.join(dir, 'root'), path.join(dir, 'component.plist'));
  const entries = JSON.parse(run('plutil', ['-convert', 'json', '-o', '-', plist], { capture: true }));
  assert.equal(entries.length, 1);
  assert.equal(entries[0].BundleIsRelocatable, false);
  fs.rmSync(dir, { recursive: true, force: true });
});

test('readback must preserve each original bundle, not just their count', () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'pin-swap-'));
  try {
    const first = [{ RootRelativeBundlePath: 'Library/A.app', BundleIsRelocatable: true },
                   { RootRelativeBundlePath: 'Library/B.app', BundleIsRelocatable: true }];
    const pinned = pinBundles(first);
    for (const [mutate, shouldPass] of [[x => x, true], [x => [x[0], x[0]], false],
                [x => [{ ...x[0], RootRelativeBundlePath: 'Library/C.app' }, x[1]], false]]) {
      let n = 0;
      const run = (cmd, args, opt = {}) => opt.capture ? JSON.stringify((n++ === 0 ? first : mutate(pinned))) : '';
      const verify = () => writePinnedComponentPlist(run, dir, path.join(dir, 'test.plist'));
      if (shouldPass) assert.doesNotThrow(verify); else assert.throws(verify);
    }
  } finally { fs.rmSync(dir, { recursive: true, force: true }); }
});

test('staged top-level paths must be present once in installer analysis', () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'pin-stage-fixture-'));
  try {
    const expected = ['Library/Audio/Components/Fixture.component', 'Library/Audio/VST3/Fixture.vst3',
                      'Library/Vendor/Meter Helper.app'];
    const asPlist = values => values.map(RootRelativeBundlePath => ({ RootRelativeBundlePath, BundleIsRelocatable: true }));
    const readback = (values, roots) => {
      const entries = asPlist(values);
      const run = (_, __, opt = {}) => opt.capture
        ? JSON.stringify(captures++ === 0 ? entries : pinBundles(entries)) : '';
      let captures = 0;
      return writePinnedComponentPlist(run, dir, path.join(dir, 'stage.plist'), roots);
    };
    assert.doesNotThrow(() => readback(expected, expected));
    assert.doesNotThrow(() => readback([...expected, expected[2] + '/Contents/PlugIns/Meter.bundle'], expected));
    assert.throws(() => readback(expected.slice(0, 2), expected), /component inventory/);
    assert.throws(() => readback([...expected, expected[0]], expected), /component inventory/);
    assert.throws(() => readback([...expected, 'Library/Vendor/Another.app'], expected), /component inventory/);
    assert.throws(() => readback(expected, [...expected, expected[0]]), /component inventory/);
  } finally { fs.rmSync(dir, { recursive: true, force: true }); }
});
