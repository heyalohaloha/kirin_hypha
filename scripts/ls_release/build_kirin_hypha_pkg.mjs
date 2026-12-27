#!/usr/bin/env node
import childProcess from 'node:child_process';
import { buildInstallerRecoveryScripts } from './pkg_recovery_scripts.mjs';
import { buildPkgDistribution } from './pkg_distribution_checks.mjs';
import { finishPkgStaple } from './pkg_staple.mjs';
import { createPkgStapleContext, requireFreshPackage } from './pkg_release_recovery.mjs';
import { stageLegalDelivery, verifyLegalDelivery } from '../provenance/legal_delivery.mjs';
import crypto from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { readHyphaPackageVersion } from './hypha_package_version.mjs';
import { fileURLToPath } from 'node:url';
import { verifyAaxBundle, verifyAaxBundleCopy } from './aax_bundle_verify.mjs';
import {
  verifyMacAaxNotarizationReceipt,
} from './aax_notarization_receipt.mjs';
import { loadMacAaxBundleManifest } from './kirin_hypha_aax_bundles.mjs';
import { validateAuPayload } from './pkg_au_payload_identity.mjs';
import { writePinnedComponentPlist } from './pkg_component_plist.mjs';
import { loadMacShipBundleManifest } from './kirin_hypha_ship_bundles.mjs';
import { rejectU07qPayload, rejectKnownTrialBinary } from './pkg_forbidden_diagnostics.mjs';
import { normalizeContainerDirectories, verifyContainerDirectories, verifyArchivedBundleDestinations } from './pkg_payload_modes.mjs';
import { APP_HELPER, stageAppHelper, verifyExpandedAppHelper, verifySignedAppHelper,
  macAppPayloadIdentity, verifyMacAppPayloadIdentity } from './pkg_app_helper.mjs';
import { inspectMacBundle, inspectMacTree, validatePublicKey } from '../updates/update_key_binding.mjs';
import {
  readReleaseSourceIdentity,
  requireCleanReleaseSource,
} from './release_source_identity.mjs';

const SCRIPT_DIR = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(SCRIPT_DIR, '..', '..');
const TEAM_ID = process.env.KIRIN_TEAM_ID || '7N8BSMA684';
const NOTARY_PROFILE = process.env.KIRIN_NOTARY_PROFILE || 'kirin-notarize';
const SKIP_SIGN = process.env.KIRIN_SKIP_PKG_SIGN === '1';
const SKIP_NOTARIZE = process.env.KIRIN_SKIP_PKG_NOTARIZE === '1' || SKIP_SIGN;
const RELEASE_DIR = path.resolve(
  ROOT,
  process.env.KIRIN_RELEASE_DIR || (SKIP_SIGN ? '/tmp/kirin_hypha_pkg_smoke' : 'dist/LS_UPLOAD'),
);
const VERSION = readCargoVersion();
const PACKAGE_BASE = `Kirin-Hypha-${VERSION}-macOS-Universal`;
const PACKAGE_NAME = SKIP_SIGN ? `${PACKAGE_BASE}-UNSIGNED-DO-NOT-UPLOAD.pkg` : `${PACKAGE_BASE}.pkg`;
const PACKAGE_PATH = path.join(RELEASE_DIR, PACKAGE_NAME);
const COMPONENT_ID = 'com.kirinmastering.hypha.plugins';
const PRODUCT_ID = 'com.kirinmastering.hypha.installer';
const WITH_AAX = process.argv.includes('--with-aax');
const HELP_ONLY = process.argv.includes('--help') || process.argv.includes('-h');
const shipManifest = HELP_ONLY ? null : loadMacShipBundleManifest({ root: ROOT });
const aaxManifest = WITH_AAX && !HELP_ONLY ? loadMacAaxBundleManifest({ root: ROOT }) : null;
const bundles = [...(shipManifest?.bundles || []), ...(aaxManifest?.bundles || [])];
const UPDATE_PUBLIC_KEY = process.env.KIRIN_HYPHA_UPDATE_PUBLIC_KEY || '';
const LEGAL_RELATIVE = 'Library/Application Support/Kirin Hypha/Legal';

function usage() {
  return `Usage:
  node scripts/ls_release/build_kirin_hypha_pkg.mjs [--with-aax] [--resume-staple] [--print-staple-context]

Options:
  --with-aax                     Include verified PRE/POST AAX bundles
  --print-staple-context         Print private context only; no build/sign/network
  --resume-staple                Resume only the retained signed PKG/notary submission
  KIRIN_PKG_STAPLE_STATE         Private receipt path (ignored release_state)

Environment:
  KIRIN_RELEASE_DIR=<dir>       Output dir. Default: dist/LS_UPLOAD; unsigned default: /tmp/kirin_hypha_pkg_smoke
  KIRIN_INSTALLER_IDENTITY=<id> Developer ID Installer common name
  KIRIN_TEAM_ID=<team>          Developer team id. Default: ${TEAM_ID}
  KIRIN_NOTARY_PROFILE=<name>   notarytool keychain profile. Default: ${NOTARY_PROFILE}
  KIRIN_SKIP_PKG_SIGN=1         Build an UNSIGNED-DO-NOT-UPLOAD smoke package
  KIRIN_SKIP_PKG_NOTARIZE=1     Sign but do not notarize/staple
  KIRIN_HYPHA_UPDATE_PUBLIC_KEY Approved public key; explicit empty default disables checking
`;
}

function log(message) {
  console.log(`[build-kirin-hypha-pkg] ${message}`);
}

function run(command, args, options = {}) {
  log(`${command} ${args.map((arg) => (/\s/.test(arg) ? JSON.stringify(arg) : arg)).join(' ')}`);
  const result = childProcess.spawnSync(command, args, {
    cwd: ROOT,
    encoding: 'utf8',
    stdio: options.capture ? ['ignore', 'pipe', 'pipe'] : 'inherit',
  });
  if (result.status !== 0) {
    const details = options.capture ? `${result.stdout || ''}${result.stderr || ''}`.trim() : '';
    throw new Error(`${command} exited with ${result.status}${details ? `\n${details}` : ''}`);
  }
  return result.stdout || '';
}

function stapleCommand(command, args) {
  log(`${command} ${args.slice(0, 2).join(' ')}`);
  const result = childProcess.spawnSync(command, args, { cwd: ROOT, encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'] });
  return { status: result.status, stdout: result.stdout || '', stderr: result.stderr || '',
    ...(result.error ? { error: { code: result.error.code } } : {}) };
}

function stapleContext(releaseIdentity) {
  return createPkgStapleContext({ root: ROOT, packagePath: PACKAGE_PATH, source: releaseIdentity,
    version: VERSION, aaxIncluded: WITH_AAX, updatePublicKey: UPDATE_PUBLIC_KEY,
    statePath: process.env.KIRIN_PKG_STAPLE_STATE || `release_state/pkg-staple/${VERSION}-${releaseIdentity.commit}/receipt.json`,
    binding: process.env.KIRIN_PKG_STAPLE_BINDING, keychainProfile: NOTARY_PROFILE });
}
function localPackageVerification(releaseIdentity, updateCheck) {
  run('pkgutil', ['--payload-files', PACKAGE_PATH], { capture: true });
  const actual = updateCheck || verifyPackagedPayload(PACKAGE_PATH, releaseIdentity);
  run('pkgutil', ['--check-signature', PACKAGE_PATH]);
  run('spctl', ['-a', '-vv', '-t', 'install', PACKAGE_PATH]);
  return actual;
}

function readCargoVersion() {
  const toml = fs.readFileSync(path.join(ROOT, 'crates/hypha_pre/Cargo.toml'), 'utf8');
  const match = toml.match(/^version\s*=\s*"([^"]+)"/m);
  if (!match) throw new Error('version not found in crates/hypha_pre/Cargo.toml');
  return match[1];
}

function findInstallerIdentity() {
  if (process.env.KIRIN_INSTALLER_IDENTITY) return process.env.KIRIN_INSTALLER_IDENTITY;
  const output = run('security', ['find-identity', '-v', '-p', 'basic'], { capture: true });
  const matches = [...output.matchAll(/^\s*\d+\)\s+[A-F0-9]+\s+"(Developer ID Installer:[^"]+\(([^)]+)\))"/gm)];
  const match = matches.find((item) => item[2] === TEAM_ID) || matches[0];
  if (!match) {
    throw new Error(`Developer ID Installer identity not found for team ${TEAM_ID}. Install the Apple Developer ID Installer certificate, then rerun.`);
  }
  return match[1];
}

function plistValue(plist, key) {
  return run('/usr/libexec/PlistBuddy', ['-c', `Print :${key}`, plist], { capture: true }).trim();
}

function verifySourceBundle(bundle, releaseIdentity) {
  const source = bundle.sourcePath;
  if (!fs.existsSync(source)) {
    throw new Error(`${bundle.label} missing: ${path.relative(ROOT, source)}`);
  }
  const binary = path.join(source, 'Contents/MacOS', bundle.executable_name);
  rejectKnownTrialBinary(binary);
  const archs = run('lipo', ['-archs', binary], { capture: true }).trim().split(/\s+/);
  if (!archs.includes('x86_64') || !archs.includes('arm64')) {
    throw new Error(`${bundle.label} is not universal: ${archs.join(' ')}`);
  }
  const libs = run('otool', ['-L', binary], { capture: true });
  for (const forbidden of ['WebKit.framework', 'DiscRecording.framework']) {
    if (libs.includes(forbidden)) throw new Error(`${bundle.label} links forbidden ${forbidden}`);
  }
  const plist = path.join(source, 'Contents/Info.plist');
  for (const key of ['CFBundleShortVersionString', 'CFBundleVersion']) {
    const actual = plistValue(plist, key);
    if (actual !== VERSION) throw new Error(`${bundle.label} ${key}=${actual}, expected ${VERSION}`);
  }
  if (bundle.kind === 'au') {
    const value = JSON.parse(run('plutil', ['-convert', 'json', '-o', '-', plist], { capture: true }));
    const usage = validateAuPayload(value.AudioComponents, bundle.role).resourceUsage ?? {};
    if (usage['temporary-exception.files.all.read-write'] !== true) {
      throw new Error(`${bundle.label} AU resourceUsage missing files.all`);
    }
  }
  inspectMacBundle(source, UPDATE_PUBLIC_KEY);
  if (bundle.kind === 'aax') {
    verifyAaxBundle({
      bundlePath: source,
      executableName: bundle.executable_name,
      bundleIdentifier: bundle.bundle_identifier,
      version: VERSION,
      sourceId: releaseIdentity.commit,
      sourceState: 'clean source',
      requireDistribution: true,
      requireNativeOnly: true,
    });
  } else {
    run('codesign', ['--verify', '--deep', '--strict', '--verbose=2', source]);
    run('codesign', ['--verify', '--deep', '--strict', '--check-notarization', '--verbose=2', source]);
  }
}

function verifyShipBundleContract(installedRoot) {
  const args = [
    'run', '--quiet', '--package', 'xtask', '--',
    'ship-bundle-verify',
    '--build-root', shipManifest.defaultBuildRoot,
  ];
  if (installedRoot) args.push('--installed-root', installedRoot);
  run('cargo', args);
}

function writeRecoveryScripts(scriptsDir, packageBundles) {
  const systemPaths = [...new Set([...packageBundles.flatMap(bundle =>
    [bundle.install_relative, ...bundle.legacy_install_relative]), APP_HELPER.installRelative])];
  const requiredPaths = [...packageBundles.map(bundle => bundle.install_relative), APP_HELPER.installRelative];
  const scripts = buildInstallerRecoveryScripts({version: VERSION, teamId: TEAM_ID, signed: !SKIP_SIGN,
    systemPaths, requiredPaths});
  for (const [name, contents] of Object.entries(scripts)) {
    const file = path.join(scriptsDir, name);
    fs.writeFileSync(file, contents);
    fs.chmodSync(file, 0o755);
  }
}

function payloadInstallKBytes(root) {
  const visit = file => {
    const info = fs.lstatSync(file);
    if (info.isDirectory() && !info.isSymbolicLink()) {
      return Math.max(1, Math.ceil(info.size / 1024)) +
        fs.readdirSync(file).reduce((total,name)=>total+visit(path.join(file,name)),0);
    }
    return Math.max(1, Math.ceil(info.size / 1024));
  };
  return visit(root);
}

function sha512Base64(filePath) {
  const hash = crypto.createHash('sha512');
  hash.update(fs.readFileSync(filePath));
  return hash.digest('base64');
}

function sha256Hex(filePath) {
  const hash = crypto.createHash('sha256');
  hash.update(fs.readFileSync(filePath));
  return hash.digest('hex');
}

function formatMiB(bytes) {
  return `${(bytes / 1024 / 1024).toFixed(2)} MB`;
}

function findBundleDirectories(root, expectedNames) {
  const matches = new Map(expectedNames.map((name) => [name, []]));
  function visit(directory) {
    for (const entry of fs.readdirSync(directory, { withFileTypes: true })) {
      const absolute = path.join(directory, entry.name);
      if (entry.isDirectory() && matches.has(entry.name)) {
        matches.get(entry.name).push(absolute);
      } else if (entry.isDirectory()) {
        visit(absolute);
      }
    }
  }
  visit(root);
  return matches;
}

function verifyPackagedPayload(packagePath, releaseIdentity, stagedApp = null) {
  const temporary = fs.mkdtempSync(path.join(os.tmpdir(), 'kirin-hypha-pkg-expand-'));
  const expanded = path.join(temporary, 'expanded');
  try {
    run('pkgutil', ['--expand-full', packagePath, expanded]);
    rejectU07qPayload(expanded);
    // pkgutil restores the archived modes: every folder above a bundle or Legal stays 755.
    const anchor = bundles[0].install_relative;
    const matches = findBundleDirectories(expanded, bundles.map((bundle) => path.basename(bundle.install_relative)));
    const anchors = matches.get(path.basename(anchor)).filter((candidate) => candidate.endsWith(`/${anchor}`));
    if (anchors.length !== 1) throw new Error('Expanded PKG must contain one plug-in payload root');
    const archivedPayloadRoot = anchors[0].slice(0, -anchor.length - 1);
    verifyArchivedBundleDestinations(archivedPayloadRoot, bundles, matches);
    verifyContainerDirectories(archivedPayloadRoot, [
      ...bundles.map((bundle) => bundle.install_relative),
      APP_HELPER.installRelative,
      ...(process.env.KIRIN_HYPHA_LEGAL_DIR ? [LEGAL_RELATIVE] : []),
    ]);
    if (process.env.KIRIN_HYPHA_LEGAL_DIR) {
      const matches = findBundleDirectories(expanded, ['Legal']).get('Legal')
        .filter(p => p.endsWith(`/${LEGAL_RELATIVE}`));
      if (matches.length !== 1) throw new Error('Expanded PKG must contain one source/legal delivery');
      // Every account must be able to read the installed notices (modes travel in the payload).
      const actual = verifyLegalDelivery(matches[0], releaseIdentity.commit, { distributed: true });
      const expected = verifyLegalDelivery(process.env.KIRIN_HYPHA_LEGAL_DIR, releaseIdentity.commit);
      if (JSON.stringify(actual) !== JSON.stringify(expected)) throw new Error('Expanded PKG legal inventory mismatch');
    }
    const expandedHelper = verifyExpandedAppHelper(expanded, VERSION, run);
    if (stagedApp) {
      if (expandedHelper !== path.join(archivedPayloadRoot, APP_HELPER.installRelative))
        throw new Error('APP helper is not part of the same archived plug-in payload');
      verifyMacAppPayloadIdentity(archivedPayloadRoot, stagedApp.specs, stagedApp.identity);
    }
    // The actual archived helper must also satisfy the runtime publisher.
    if (!SKIP_SIGN) verifySignedAppHelper(expandedHelper, run, { checkNotarization: false });
    const updateCheck = inspectMacTree(expanded, UPDATE_PUBLIC_KEY, WITH_AAX ? 6 : 4);
    if (!WITH_AAX) return updateCheck;
    const payloadDirectories = new Set(aaxManifest.bundles.map((bundle) =>
      path.dirname(path.join(archivedPayloadRoot, bundle.install_relative))));
    if (payloadDirectories.size !== 1) {
      throw new Error('expanded pkg AAX bundles do not share one plug-in directory');
    }
    verifyMacAaxNotarizationReceipt({
      root: ROOT,
      artifactDir: aaxManifest.defaultBuildRoot,
      payloadDir: [...payloadDirectories][0],
    });
    return updateCheck;
  } finally {
    fs.rmSync(temporary, { recursive: true, force: true });
  }
}

function buildPackage() {
  if (HELP_ONLY) {
    console.log(usage());
    return;
  }
  const unknown = process.argv.slice(2).filter((arg) => !['--with-aax', '--resume-staple', '--print-staple-context'].includes(arg));
  if (unknown.length > 0) throw new Error(`unknown option: ${unknown[0]}`);
  if (process.argv.includes('--print-staple-context')) {
    console.log(JSON.stringify(stapleContext(readReleaseSourceIdentity({ root: ROOT }))));
    return;
  }
  const packageVersion = readHyphaPackageVersion(ROOT);
  if (packageVersion !== VERSION) throw new Error('Hypha packaging version changed; restart the build');
  validatePublicKey(UPDATE_PUBLIC_KEY);

  const releaseIdentity = SKIP_SIGN
    ? readReleaseSourceIdentity({ root: ROOT })
    : requireCleanReleaseSource({ root: ROOT });
  if (!SKIP_SIGN && !process.env.KIRIN_HYPHA_LEGAL_DIR) {
    throw new Error('Signed distribution requires retained source/legal delivery');
  }
  const recovery = stapleContext(releaseIdentity);
  if (process.argv.includes('--resume-staple')) {
    if (SKIP_SIGN || SKIP_NOTARIZE) throw new Error('Staple resume requires the signed notarized route');
    finishPkgStaple(recovery, { resume: true, run: stapleCommand,
      verifyLocal: () => localPackageVerification(releaseIdentity) });
    log('resumed retained PKG staple/verification; no build/sign/submit');
    return;
  }
  requireFreshPackage(recovery, { unsignedSmoke: SKIP_SIGN });
  const aaxMaterialization = WITH_AAX
    ? fs.mkdtempSync(path.join(os.tmpdir(), 'kirin-hypha-pkg-aax-'))
    : null;
  if (aaxMaterialization) {
    process.once('exit', () => fs.rmSync(aaxMaterialization, { recursive: true, force: true }));
  }
  const aaxNotarization = WITH_AAX
    ? verifyMacAaxNotarizationReceipt({
      root: ROOT,
      artifactDir: aaxManifest.defaultBuildRoot,
      keychainProfile: NOTARY_PROFILE,
      online: true,
      materializeDir: aaxMaterialization,
    })
    : null;
  const verifiedAaxBundles = WITH_AAX
    ? aaxManifest.bundles.map((bundle) => ({
      ...bundle,
      sourcePath: path.join(aaxMaterialization, path.basename(bundle.sourcePath)),
    }))
    : [];
  const packageBundles = [...shipManifest.bundles, ...verifiedAaxBundles];
  verifyShipBundleContract();
  for (const bundle of packageBundles) verifySourceBundle(bundle, releaseIdentity);
  const identity = SKIP_SIGN ? null : findInstallerIdentity();
  if (identity) log(`using Developer ID Installer identity ${identity}`);
  if (SKIP_SIGN) log('building unsigned smoke package; do not upload this file');

  fs.mkdirSync(RELEASE_DIR, { recursive: true });
  const workDir = fs.mkdtempSync(path.join(os.tmpdir(), 'kirin-hypha-pkg-'));
  process.once('exit', () => fs.rmSync(workDir, { recursive: true, force: true }));
  const payloadRoot = path.join(workDir, 'payload');
  const scriptsDir = path.join(workDir, 'scripts');
  fs.mkdirSync(payloadRoot, { recursive: true });
  const legalDelivery = process.env.KIRIN_HYPHA_LEGAL_DIR
    ? stageLegalDelivery(process.env.KIRIN_HYPHA_LEGAL_DIR,
      path.join(payloadRoot, LEGAL_RELATIVE), releaseIdentity.commit)
    : null;
  fs.mkdirSync(scriptsDir, { recursive: true });
  writeRecoveryScripts(scriptsDir, packageBundles);

  for (const bundle of packageBundles) {
    const destination = path.join(payloadRoot, bundle.install_relative);
    fs.mkdirSync(path.dirname(destination), { recursive: true });
    run('ditto', [bundle.sourcePath, destination]);
    if (bundle.kind === 'aax') {
      verifyAaxBundleCopy({
        sourcePath: bundle.sourcePath,
        destinationPath: destination,
        spec: bundle,
        version: VERSION,
        sourceId: releaseIdentity.commit,
        sourceState: 'clean source',
        requireDistribution: true,
        requireNativeOnly: true,
      });
    }
  }
  verifyShipBundleContract(payloadRoot);
  // The ship manifest already resolves its build root to an absolute path.
  const helperBuildRoot = shipManifest.defaultBuildRoot;
  if (!SKIP_SIGN) {
    const helper = path.join(helperBuildRoot, APP_HELPER.sourceRelative);
    verifySignedAppHelper(helper, run);
  }
  const helperRelative = stageAppHelper(helperBuildRoot, payloadRoot, VERSION, run, { universal: true });
  normalizeContainerDirectories(payloadRoot, [
    ...packageBundles.map((bundle) => bundle.install_relative),
    helperRelative,
    ...(legalDelivery ? [LEGAL_RELATIVE] : []),
  ]);

  const stagedApp = { specs: packageBundles, identity: macAppPayloadIdentity(payloadRoot, packageBundles) };
  rejectU07qPayload(payloadRoot);
  const componentPkg = path.join(workDir, 'KirinHyphaPlugins.pkg');
  const componentPlist = writePinnedComponentPlist(run, payloadRoot, path.join(workDir, 'KirinHyphaPlugins.plist'),
    [...packageBundles.map(bundle => bundle.install_relative), helperRelative]);
  run('pkgbuild', [
    '--root', payloadRoot,
    '--component-plist', componentPlist,
    '--scripts', scriptsDir,
    '--identifier', COMPONENT_ID,
    '--version', VERSION,
    '--install-location', '/',
    componentPkg,
  ]);

  fs.rmSync(PACKAGE_PATH, { force: true });
  const {distribution,strings} = buildPkgDistribution({
    version: VERSION, componentId: COMPONENT_ID, productId: PRODUCT_ID,
    packageFile: path.basename(componentPkg), minimumKB: payloadInstallKBytes(payloadRoot),
  });
  const distributionPath = path.join(workDir, 'Distribution.xml');
  const distributionResources = path.join(workDir, 'DistributionResources');
  fs.writeFileSync(distributionPath, distribution);
  for (const [locale,body] of Object.entries(strings)) {
    const directory = path.join(distributionResources, locale + '.lproj');
    fs.mkdirSync(directory, {recursive:true});
    fs.writeFileSync(path.join(directory,'Localizable.strings'),body);
  }
  const productArgs = ['--distribution', distributionPath, '--package-path', workDir,
    '--resources', distributionResources];
  if (identity) productArgs.push('--sign', identity, '--timestamp');
  productArgs.push(PACKAGE_PATH);
  run('productbuild', productArgs);

  run('pkgutil', ['--payload-files', PACKAGE_PATH], { capture: true });
  const updateCheck = verifyPackagedPayload(PACKAGE_PATH, releaseIdentity, stagedApp);
  log('POST/helper payload identity: ' + JSON.stringify(stagedApp.identity));
  if (!SKIP_SIGN) {
    run('pkgutil', ['--check-signature', PACKAGE_PATH]);
  }

  const size = fs.statSync(PACKAGE_PATH).size;
  const metadata = {
    schema: 'kirin-hypha-pkg-artifact-v1',
    product: 'Kirin Hypha',
    version: VERSION,
    updateCheck,
    legalDelivery,
    fileName: path.basename(PACKAGE_PATH),
    path: path.relative(ROOT, PACKAGE_PATH),
    signed: !SKIP_SIGN,
    aaxIncluded: WITH_AAX,
    aaxNotarization: aaxNotarization ? {
      submissionId: aaxNotarization.receipt.submission.id,
      status: aaxNotarization.receipt.submission.status,
      receiptSha256: sha256Hex(aaxNotarization.receiptPath),
    } : null,
    source: {
      commit: releaseIdentity.commit,
      bNumber: releaseIdentity.bNumber,
    },
    generatedAt: new Date().toISOString(),
  };
  let sidecar;
  if (!SKIP_NOTARIZE) {
    sidecar = finishPkgStaple(recovery, { metadata, run: stapleCommand,
      verifyLocal: () => localPackageVerification(releaseIdentity, updateCheck) });
  } else {
    sidecar = { ...metadata, size, sha512: sha512Base64(PACKAGE_PATH), sha256: sha256Hex(PACKAGE_PATH),
      lsDisplaySize: formatMiB(size), notarized: false, notarization: null };
    fs.writeFileSync(`${PACKAGE_PATH}.json`, `${JSON.stringify(sidecar, null, 2)}\n`);
    fs.writeFileSync(`${PACKAGE_PATH}.sha256`, `${sidecar.sha256}  ${sidecar.fileName}\n`);
  }
  fs.rmSync(workDir, { recursive: true, force: true });
  if (aaxMaterialization) fs.rmSync(aaxMaterialization, { recursive: true, force: true });

  log(`wrote ${PACKAGE_PATH}`);
  log(`size ${sidecar.size} (${sidecar.lsDisplaySize})`);
  log(`sha512 ${sidecar.sha512}`);
  log(`sha256 ${sidecar.sha256}`);
}

try {
  buildPackage();
} catch (error) {
  console.error(`[build-kirin-hypha-pkg] ERROR: ${error.message}`);
  process.exit(error.exitCode === 2 ? 2 : 1);
}
