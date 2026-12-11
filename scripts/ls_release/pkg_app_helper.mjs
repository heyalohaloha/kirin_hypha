import fs from 'node:fs';
import path from 'node:path';

export const APP_HELPER = Object.freeze({
  sourceRelative: 'KirinHyphaAppHelper_artefacts/Release/HyphaAppHelper.app',
  installRelative: 'Library/Application Support/Kirin Hypha/APP/HyphaAppHelper.app',
  bundleId: 'com.kirinmastering.hypha.apphelper',
  executable: 'HyphaAppHelper',
});

// Same fixed publisher and identifier as PostHelperMacBundleInspection.cpp;
// a valid signature from a different team is not a valid APP payload.
const PRODUCT_REQUIREMENT = 'anchor apple generic and identifier "com.kirinmastering.hypha.apphelper"'
  + ' and certificate leaf[subject.OU] = "7N8BSMA684"';

export function verifySignedAppHelper(bundlePath, run, { checkNotarization = true } = {}) {
  run('codesign', ['--verify', '--deep', '--strict', '--all-architectures',
    '-R=' + PRODUCT_REQUIREMENT, '--verbose=2', bundlePath]);
  if (checkNotarization) {
    run('codesign', ['--verify', '--deep', '--strict', '--check-notarization', '--verbose=2', bundlePath]);
  }
}

function requireType(file, directory = false) {
  const stat = fs.lstatSync(file);
  if (directory ? !stat.isDirectory() : !stat.isFile()) throw new Error('Invalid APP helper path: ' + file);
  return stat;
}

export function verifyAppHelper(bundlePath, version, run, { universal = false } = {}) {
  requireType(bundlePath, true);
  const contents = path.join(bundlePath, 'Contents');
  requireType(contents, true);
  const plist = path.join(contents, 'Info.plist');
  requireType(plist);
  const binaryDirectory = path.join(contents, 'MacOS');
  requireType(binaryDirectory, true);
  const binary = path.join(binaryDirectory, APP_HELPER.executable);
  if (!(requireType(binary).mode & 0o100)) throw new Error('APP helper executable must be executable');
  const info = JSON.parse(run('plutil', ['-convert', 'json', '-o', '-', plist], { capture: true }));
  if (info.CFBundleIdentifier !== APP_HELPER.bundleId
      || info.CFBundleExecutable !== APP_HELPER.executable
      || info.CFBundleVersion !== version || info.CFBundleShortVersionString !== version
      || typeof info.NSAudioCaptureUsageDescription !== 'string' || !info.NSAudioCaptureUsageDescription.trim()
      || info.KirinHyphaProductControlProtocol !== 1) {
    throw new Error('APP helper identity, version, capture description or protocol mismatch');
  }
  // JSON collapses plist real 1.0 to Number 1. Match the shipped Core Foundation gate,
  // which requires an actual plist integer, not a real, bool or string.
  const protocolType = run('plutil', ['-type', 'KirinHyphaProductControlProtocol', plist], { capture: true }).trim();
  if (protocolType !== 'integer') throw new Error('APP helper protocol must be a plist integer');
  if (universal) {
    const archs = run('lipo', ['-archs', binary], { capture: true }).trim().split(/\s+/);
    if (!archs.includes('arm64') || !archs.includes('x86_64')) {
      throw new Error('APP helper must be universal');
    }
  }
}

export function stageAppHelper(buildRoot, payloadRoot, version, run, options) {
  const source = path.join(buildRoot, APP_HELPER.sourceRelative);
  const destination = path.join(payloadRoot, APP_HELPER.installRelative);
  verifyAppHelper(source, version, run, options);
  // Payload roots are freshly made by the package builder; a collision is an error.
  if (fs.lstatSync(destination, { throwIfNoEntry: false })) throw new Error('APP helper destination already exists');
  fs.mkdirSync(path.dirname(destination), { recursive: true });
  run('ditto', [source, destination]);
  verifyAppHelper(destination, version, run, options);
  return APP_HELPER.installRelative;
}

function helperCandidates(root) {
  const found = [];
  const pending = [root];
  const name = path.basename(APP_HELPER.installRelative);
  while (pending.length) {
    const current = pending.pop();
    for (const entry of fs.readdirSync(current, { withFileTypes: true })) {
      const child = path.join(current, entry.name);
      if (entry.name === name) found.push(child);
      else if (entry.isDirectory()) pending.push(child);
    }
  }
  return found;
}

export function verifyExpandedAppHelper(expandedRoot, version, run) {
  const matches = helperCandidates(expandedRoot);
  if (matches.length !== 1 || !matches[0].endsWith(path.sep + APP_HELPER.installRelative)) {
    throw new Error('Expanded package must have exactly one APP helper at the system location');
  }
  const app = matches[0];
  const contents = path.join(app, 'Contents');
  const macos = path.join(contents, 'MacOS');
  for (const member of [app, contents, macos]) {
    if (requireType(member, true).mode & 0o022) throw new Error('Packaged APP helper directory is writable by group or others');
  }
  // The metadata controls the helper's product protocol and bundle identity.
  // A read-only directory does not make an existing writable file read-only.
  for (const member of [path.join(contents, 'Info.plist'), path.join(macos, APP_HELPER.executable)]) {
    if (requireType(member).mode & 0o022) throw new Error('Packaged APP helper file is writable by group or others: ' + member);
  }
  verifyAppHelper(app, version, run, { universal: true });
  return app;
}
