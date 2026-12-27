import fs from 'node:fs';
import { isDeepStrictEqual } from 'node:util';

// Installer relocates a bundle in a component package to any other copy with the same
// bundle identifier it finds on the Mac (a backup, an expanded zip, a build folder). The
// plug-ins and the APP helper must land only where Hypha and the DAWs look for them, so
// every bundle in the payload is written as not relocatable.

export function pinBundles(entries) {
  if (!Array.isArray(entries) || entries.length === 0) {
    throw new Error('pkgbuild --analyze found no bundle to pin');
  }
  return entries.map((entry) => ({ ...entry, BundleIsRelocatable: false }));
}

// Compare analyzer paths with the staged distribution inventory, not just the
// count written back. Expected paths are the already verified package members.
export function requirePinnedTopLevelInventory(entries, expected) {
  const paths = entries.map(entry => entry.RootRelativeBundlePath);
  if (expected.length === 0 || new Set(expected).size !== expected.length
      || paths.some(name => typeof name !== 'string' || name.length === 0)
      || new Set(paths).size !== paths.length
      || expected.some(name => !paths.includes(name))
      || paths.some(name => !expected.some(root => name === root || name.startsWith(root + '/')))) {
    throw new Error('component inventory does not match the staged package bundle paths');
  }
}

export function writePinnedComponentPlist(run, payloadRoot, plistPath, expected = null) {
  run('pkgbuild', ['--analyze', '--root', payloadRoot, plistPath]);
  const entries = JSON.parse(run('plutil', ['-convert', 'json', '-o', '-', plistPath], { capture: true }));
  const pinned = pinBundles(entries);
  if (expected !== null) requirePinnedTopLevelInventory(pinned, expected);
  fs.writeFileSync(plistPath, JSON.stringify(pinned));
  run('plutil', ['-convert', 'xml1', plistPath]);
  const check = JSON.parse(run('plutil', ['-convert', 'json', '-o', '-', plistPath], { capture: true }));
  if (!isDeepStrictEqual(check, pinned)) {
    throw new Error('pinned component plist changed on readback (bundle identity, path, or relocation policy)');
  }
  return plistPath;
}
