import fs from 'node:fs';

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

export function writePinnedComponentPlist(run, payloadRoot, plistPath) {
  run('pkgbuild', ['--analyze', '--root', payloadRoot, plistPath]);
  const entries = JSON.parse(run('plutil', ['-convert', 'json', '-o', '-', plistPath], { capture: true }));
  const pinned = pinBundles(entries);
  fs.writeFileSync(plistPath, JSON.stringify(pinned));
  run('plutil', ['-convert', 'xml1', plistPath]);
  const check = JSON.parse(run('plutil', ['-convert', 'json', '-o', '-', plistPath], { capture: true }));
  if (check.length !== entries.length || check.some((entry) => entry.BundleIsRelocatable !== false)) {
    throw new Error('component plist still allows relocation');
  }
  return plistPath;
}
