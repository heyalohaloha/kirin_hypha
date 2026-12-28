import { isDeepStrictEqual } from 'node:util';
import { validateLightHostRuns, validateDistinctHostObservations } from './hypha_release_light_evidence.mjs';
import { releaseComplete } from './release_stages.mjs';
import { verifyReaperEvidenceForState } from '../acceptance/reaper_run.mjs';
// Candidate-bound evidence. Reports are attestations backed by retained files, never auto-PASS.
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import { buildTreeManifest } from './aax_submission_archive.mjs';
import { CONDITIONAL_HOST_TESTS } from './release_scope.mjs';
import { checkFixRows, checkOwnerDecisions, deferredRow, EVIDENCE_KINDS, missingEvidenceKind, OWNER_DEFERRED } from './hypha_release_criteria.mjs';
export { CI_ORACLES, FIX_ROWS_SCHEMA, fixRows, hostTestIds, OWNER_DECISION_SCHEMA, OWNER_DEFERRED } from './hypha_release_criteria.mjs';

export const SCHEMA = 'kirin-hypha-release-pipeline-v2';
// Every release: one ordinary pass per format on the bytes users receive, and the safety rows.
// Timing rows (release_scope.mjs) join only when timing code changed. Each release-note promise
// adds its own DAW x chain rows (fix rows). Windows install, reinstall, upgrade and uninstall are
// proved by the CI lifecycle and the A5 clean install, not repeated here.
export const HOST_TESTS = [
  ...['AU', 'VST3', 'AAX'].map(f => `macOS/x86_64/${f}`),
  'Windows/x64/VST3', 'Windows/x64/AAX',
  'normal-bit-identical', 'LISTEN-clock-PDC', 'Live-Blind-anonymity',
];
export const DISTRIBUTION_TESTS = ['A4-to-A5-payload-continuity', 'macOS-clean-install',
  'Windows-clean-install', 'all-signatures', 'rollback-preparation'];
// After publication: the public downloads match and install; one DAW pass per OS on them
// (A4 already ran every format on the same bytes).
export const POST_TESTS = ['user-download-install', 'macOS-public-pass', 'Windows-public-pass'];
export const SAFETY_EXPECTED = {
  'normal-bit-identical': { mismatchedSamples: 0, latencySamples: 0, nonFiniteSamples: 0 },
  'LISTEN-clock-PDC': { wrongSourceFrames: 0, unverifiedFramesOutputAsPRE: 0, unsafeGainRestores: 0 },
  'Live-Blind-anonymity': { substitutionsCountedAsRequestedSource: 0, identityLeaks: 0 },
};
export const OWNER_OVERRIDE_SCHEMA = 'hypha-owner-acceptance-override-v1';
export const OWNER_OVERRIDE_RESULT = 'NOT_REQUIRED_OWNER_OVERRIDE';
export const hash = bytes => crypto.createHash('sha256').update(bytes).digest('hex');
export const readJson = file => JSON.parse(fs.readFileSync(file, 'utf8').replace(/^\uFEFF/, ''));
export const digest = value => hash(JSON.stringify(value));
export const resolveInput = (state, value) => path.resolve(state.root, value || '');

// An owner decision lifts one named host row from required acceptance for one release. The row,
// its expected values and the matrix stay; the decision is bound at --init and frozen with them.
export function ownerOverride(file, candidate) {
  const decision = readJson(file);
  if (decision.schema !== OWNER_OVERRIDE_SCHEMA || decision.release !== candidate.version
      || ![...HOST_TESTS, ...CONDITIONAL_HOST_TESTS].includes(decision.excludedRequiredTest)
      || decision.excludedResultMustBe !== OWNER_OVERRIDE_RESULT
      || (decision.candidateId != null && decision.candidateId !== candidate.id)) {
    throw new Error('Owner override must name one required host row of this release and candidate');
  }
  return { testId: decision.excludedRequiredTest, candidateId: candidate.id, decision: fileFact(file) };
}

export function checkBoundOwnerOverrides(state) {
  const seen = new Set();
  for (const bound of state.ownerOverrides || []) {
    const actual = ownerOverride(bound.decision.path, state.candidate);
    if (seen.has(bound.testId) || digest(actual) !== digest(bound)) throw new Error('Bound owner override decision changed');
    seen.add(bound.testId);
  }
}

export const acceptanceCriteria = state => ({ tests: state.requiredHostTests, expected: state.expected,
  evidenceMethods: Object.fromEntries((state.requiredHostTests || []).map(id => [id, state.evidenceMethods?.[id] || 'manual'])),
  ...(state.reaperKeyBindings ? { reaperKeyBindings: state.reaperKeyBindings } : {}),
  ...(state.ownerOverrides?.length ? { ownerOverrides: state.ownerOverrides } : {}),
  ...(state.fixRows ? { fixRows: state.fixRows } : {}) });

function overriddenRow(state, gate, id) {
  const override = state.ownerOverrides?.find(o => o.testId === id && o.candidateId === state.candidate.id);
  if (!override) throw new Checkpoint(`${gate}: ${id} has no owner override bound to this candidate`);
  // Re-read the decision itself: a bound path is honoured only while it is still this owner decision.
  const bound = ownerOverride(override.decision.path, state.candidate);
  if (bound.testId !== id || bound.decision.sha256 !== override.decision.sha256) {
    throw new Error(`${gate}: ${id} owner override decision changed`);
  }
  return bound.decision;
}

export function atomicJson(file, value) {
  fs.mkdirSync(path.dirname(file), { recursive: true });
  const temporary = `${file}.${process.pid}.tmp`;
  fs.writeFileSync(temporary, `${JSON.stringify(value, null, 2)}\n`, { flag: 'wx', mode: 0o600 });
  fs.renameSync(temporary, file);
}

export function safeStatePath(root, file) {
  const lexicalRoot = path.resolve(root);
  root = fs.realpathSync(root);
  const base = path.join(root, 'release_state');
  let resolved = path.resolve(lexicalRoot, file);
  if (resolved.startsWith(`${lexicalRoot}${path.sep}`)) resolved = path.resolve(root, path.relative(lexicalRoot, resolved));
  if (!resolved.startsWith(`${base}${path.sep}`) || !resolved.endsWith('.json')) {
    throw new Error('Pipeline state must be an ignored release_state/*.json path');
  }
  for (let current = resolved; current !== root && current !== path.dirname(current);
    current = path.dirname(current)) {
    if (fs.lstatSync(current, { throwIfNoEntry: false })?.isSymbolicLink()) {
      throw new Error('Pipeline state path must not traverse symlinks');
    }
  }
  return resolved;
}

export function fileFact(file) {
  const stat = fs.lstatSync(file);
  if (!stat.isFile() || stat.size === 0) throw new Error('Required artifact is not a nonempty regular file');
  const digest = crypto.createHash('sha256'), fd = fs.openSync(file, 'r');
  const same = (a, b) => a.isFile() && b.isFile() && a.dev === b.dev && a.ino === b.ino
    && a.size === b.size && a.mtimeMs === b.mtimeMs && a.ctimeMs === b.ctimeMs;
  try {
    const opened = fs.fstatSync(fd);
    if (!same(stat, opened)) throw new Error('Artifact changed while hashing');
    const buffer = Buffer.alloc(1024 * 1024); let count;
    while ((count = fs.readSync(fd, buffer)) > 0) digest.update(buffer.subarray(0, count));
    if (!same(opened, fs.fstatSync(fd)) || !same(opened, fs.lstatSync(file))) throw new Error('Artifact changed while hashing');
    return { path: path.resolve(file), bytes: opened.size, sha256: digest.digest('hex') };
  } finally { fs.closeSync(fd); }
}

export function assertIndependentDeliveryTree(directory) {
  const root = fs.lstatSync(directory);
  if (!root.isDirectory() || root.isSymbolicLink()) throw new Error('Delivery root must be a real directory');
  function visit(dir) {
    for (const name of fs.readdirSync(dir)) {
      const file = path.join(dir, name), entry = fs.lstatSync(file);
      if (entry.isDirectory()) visit(file);
      else if (!entry.isFile() || entry.nlink !== 1) throw new Error('Delivery contains a nonregular file or hardlink');
    }
  }
  visit(directory);
}

export function treeFact(directory) {
  if (fs.lstatSync(directory).isSymbolicLink()) throw new Error('Payload root must not be a symlink');
  return { path: path.resolve(directory), treeSha256: digest(buildTreeManifest(directory)) };
}

export function checkFacts(facts) {
  if (!Array.isArray(facts) || facts.length === 0) throw new Error('Stage has no retained artifact evidence');
  for (const expected of facts) {
    const actual = expected.treeSha256 ? treeFact(expected.path) : fileFact(expected.path);
    if (JSON.stringify(actual) !== JSON.stringify(expected)) {
      throw new Error('Retained artifact changed; new candidate/affected gates required, not an automatic rebuild');
    }
  }
}

export function reportTemplate(state, gate, binding, ids) {
  return { schema: 'kirin-hypha-release-evidence-v1', candidate: state.candidate,
    gate, bindingSha256: binding, tests: ids.map(id => ({ id, result: 'PENDING',
      expected: state.expected?.[id] || { passed: true }, measured: null, oracle: '', evidence: [] })) };
}

function compareExpected(expected, measured, strictArrays = false) {
  if (strictArrays && Array.isArray(expected)) return Array.isArray(measured) && expected.length === measured.length
    && expected.every((value, index) => compareExpected(value, measured[index], true));
  if (strictArrays && Array.isArray(measured)) return false;
  if (expected && typeof expected === 'object') {
    return measured && typeof measured === 'object'
      && Object.entries(expected).every(([key, value]) => compareExpected(value, measured[key], strictArrays));
  }
  return expected === measured;
}

export function validateReport(state, reportPath, gate, binding, ids) {
  if (!reportPath || !fs.existsSync(resolveInput(state, reportPath))) {
    throw new Checkpoint(`${gate}: retained exact-candidate report is required`);
  }
  const file = resolveInput(state, reportPath);
  const report = readJson(file);
  const light = state.fixRows?.schema === 'hypha-release-fix-rows-light-v1';
  const equal = (a, b) => light ? isDeepStrictEqual(a, b) : digest(a) === digest(b);
  if (report.schema !== 'kirin-hypha-release-evidence-v1' || report.gate !== gate
      || !equal(report.candidate, state.candidate) || report.bindingSha256 !== binding) {
    throw new Error(`${gate}: report candidate/payload binding mismatch`);
  }
  const facts = [fileFact(file)];
  if (!Array.isArray(report.tests) || new Set(report.tests.map(t => t.id)).size !== report.tests.length) {
    throw new Error(`${gate}: missing or duplicate test records`);
  }
  const hostObservations = [];
  for (const test of report.tests) {
    if (light) for (const evidence of test.evidence || []) {
      const actual = fileFact(resolveInput(state, evidence.path));
      const bytes = fs.readFileSync(actual.path);
      if (actual.sha256 !== evidence.sha256
          || crypto.createHash('sha256').update(bytes).digest('hex') !== evidence.sha256) {
        throw new Error(`${gate}: evidence hash mismatch`);
      }
      let schema; try { schema = JSON.parse(bytes.toString('utf8').replace(/^\uFEFF/, '')).schema; } catch {}
      if (schema === 'hypha-real-daw-run-v1' && evidence.kind !== 'host-run') {
        throw new Error('Real DAW run schema requires verified planned A4 host-run evidence');
      }
    }
    if (test.evidence?.some(item => item.kind === 'host-run') && (!light || gate !== 'A4'
      || !ids.includes(test.id) || test.result !== 'PASS'
      || !state.fixRows.rows.some(plan => plan.id === test.id && plan.kind === 'host'))) {
      throw new Error('host-run needs a verified planned A4 row');
    }
  }
  for (const id of ids) {
    const row = report.tests.find(t => t.id === id);
    if (row?.result === OWNER_DEFERRED) {
      const deferred = gate === 'A4' && deferredRow(state, id);
      if (!deferred) throw new Checkpoint(`${gate}: ${id} has no bound owner decision`);
      facts.push(deferred.decision); continue;
    }
    if (row?.result === OWNER_OVERRIDE_RESULT) { facts.push(overriddenRow(state, gate, id)); continue; }
    if (row?.result === 'FAIL') throw new Error(`${gate}: ${id} has a confirmed acceptance failure`);
    if (!row || row.result !== 'PASS') throw new Checkpoint(`${gate}: ${id} is not PASS (SKIP cannot compensate)`);
    if (row.expected == null || row.measured == null || !row.oracle?.trim()
        || !Array.isArray(row.evidence) || row.evidence.length === 0) {
      throw new Error(`${gate}: ${id} needs expected/measured, independent oracle and retained evidence`);
    }
    if (state.expected?.[id] && !equal(row.expected, state.expected[id])) {
      throw new Error(`${gate}: ${id} expected values differ from the frozen contract`);
    }
    if (!compareExpected(row.expected, row.measured, light)) throw new Error(`${gate}: ${id} measured values fail expected conditions`);
    if (gate === 'A4') facts.push(...validateLightHostRuns(state, row, binding,
      { resolveInput, fileFact, digest, compareExpected: (a, b) => compareExpected(a, b, true) }, hostObservations));
    const method = acceptanceCriteria(state).evidenceMethods[id] || 'manual';
    if (!['manual', 'reaper'].includes(method)) throw new Error(`${gate}: unknown evidence method`);
    if (gate === 'A4' && state.freeze?.criteriaSha256 !== digest(acceptanceCriteria(state))) throw new Error(`${gate}: frozen criteria changed`);
    if (method === 'reaper' && (row.evidence.filter(item => item.kind === 'reaper').length !== 1
        || row.evidence.filter(item => item.kind === 'host-identity').length !== 1
        || row.evidence.some(item => !item.kind))) throw new Error(`${gate}: REAPER evidence kind and identity required`);
    const lacking = missingEvidenceKind(state, id, row.evidence);
    if (lacking) throw new Error(`${gate}: ${id} needs retained ${lacking} evidence with path and sha256`);
    for (const evidence of row.evidence) {
      if (evidence.kind && !['attachment', 'reaper', 'host-identity',
        ...(state.fixRows?.schema === 'hypha-release-fix-rows-light-v1' ? ['host-run'] : []), ...EVIDENCE_KINDS].includes(evidence.kind)) throw new Error(`${gate}: unknown evidence kind`);
      const actual = fileFact(resolveInput(state, evidence.path));
      if (actual.sha256 !== evidence.sha256) throw new Error(`${gate}: evidence hash mismatch`);
      facts.push(actual);
      if (evidence.kind !== 'reaper') {
        let schema; try { schema = JSON.parse(fs.readFileSync(actual.path, 'utf8')).schema; } catch {}
        if (schema === 'hypha-reaper-observed-run-v1') throw new Error(`${gate}: REAPER observation requires typed evidence kind`);
      }
      if (evidence.kind === 'reaper') {
        if (method !== 'reaper') throw new Error(`${gate}: REAPER evidence method must be frozen for this row`);
        if (gate !== 'A4' || !['au', 'vst3'].includes(evidence.format)
            || id !== `macOS/x86_64/${evidence.format.toUpperCase()}`
            || path.basename(actual.path) !== 'host-observation.json') {
          throw new Error(`${gate}: REAPER evidence has an invalid host or format`);
        }
        const verified = verifyReaperEvidenceForState(state, path.dirname(actual.path), actual.sha256, evidence.format);
        const identities = row.evidence.filter(item => item.kind === 'host-identity');
        if (identities.length !== 1) throw new Error(`${gate}: independent host identity is required`);
        const identityPath = resolveInput(state, identities[0].path);
        const identityFact = fileFact(identityPath);
        if (identityFact.sha256 !== identities[0].sha256) throw new Error(`${gate}: host identity hash differs`);
        const identity = readJson(identityPath);
        if (fileFact(identityPath).sha256 !== identityFact.sha256
            || identity.schema !== 'hypha-host-identity-v1' || identity.candidate?.id !== state.candidate.id
            || identity.candidate?.commit !== state.candidate.commit || identity.bindingSha256 !== state.freeze.sha256
            || identity.processId !== verified.observation.pid || identity.os !== 'macOS'
            || typeof identity.osVersion !== 'string' || !identity.osVersion.trim()
            || typeof identity.locale !== 'string' || !identity.locale.trim()
            || identity.architecture !== 'x86_64' || typeof identity.review !== 'string' || !identity.review.trim()) {
          throw new Error(`${gate}: host identity differs or lacks independent review`);
        }
        facts.push(identityFact, ...verified.facts);
      }
    }
  }
  if (light && gate === 'A4') validateDistinctHostObservations(hostObservations);
  return facts;
}

export class Checkpoint extends Error { constructor(message) { super(message); this.name = 'Checkpoint'; } }

export function recordedEvidenceFacts(value) {
  if (!value || typeof value !== 'object') return [];
  if (Array.isArray(value)) return value.flatMap(recordedEvidenceFacts);
  const nested = Object.values(value).flatMap(recordedEvidenceFacts);
  if (typeof value.path === 'string' && typeof value.treeSha256 === 'string') {
    return [{ path: value.path, treeSha256: value.treeSha256 }, ...nested];
  }
  if (typeof value.path === 'string' && typeof value.bytes === 'number' && typeof value.sha256 === 'string') {
    return [{ path: value.path, bytes: value.bytes, sha256: value.sha256 }, ...nested];
  }
  return nested;
}

function checkReconciledEvidence(state) {
  for (const stage of Object.values(state.stages || {})) {
    const receipt = stage.reconciliation;
    if (!receipt) continue;
    if (!/^[0-9a-f]{64}$/.test(receipt.planSha256 || '') || !Array.isArray(receipt.preserved)) {
      throw new Error('Invalid reconciliation evidence');
    }
    checkFacts([receipt.profile]);
    const originals = recordedEvidenceFacts(stage.previous || []);
    for (const original of originals) {
      if (!receipt.preserved.some(item => digest(item.original) === digest(original))) {
        throw new Error('Original failure evidence is missing from reconciliation');
      }
    }
    for (const { original, retained } of receipt.preserved) {
      checkFacts([retained]);
      if (!original || original.sha256 !== retained.sha256 || original.bytes !== retained.bytes
          || original.treeSha256 !== retained.treeSha256
          || !originals.some(item => digest(item) === digest(original))) {
        throw new Error('Retained failure evidence differs');
      }
    }
  }
  if (state.windowsDeliveryBinding) {
    assertIndependentDeliveryTree(state.windowsDeliveryBinding.tree.path);
    checkFacts([state.windowsDeliveryBinding.previousProfile, state.windowsDeliveryBinding.tree]);
  }
}

export function assertState(state) {
  if (state.releaseState === 'RELEASE_COMPLETE' && !releaseComplete(state)) throw new Error('Release complete requires all required stages PASS');
  if (state.schema !== SCHEMA || !/^[0-9a-f]{40}$/.test(state.candidate?.commit || '')
      || !/^B-\d+$/.test(state.candidate?.bNumber || '')
      || !/^\d+\.\d+\.\d+$/.test(state.candidate?.version || '')
      || !/^[a-zA-Z0-9._-]{1,96}$/.test(state.candidate?.id || '')
      || !/^[0-9a-f]{64}$/.test(state.source?.fingerprint || '')) throw new Error('Invalid candidate state');
  if (state.source.commit !== state.candidate.commit || state.source.bNumber !== state.candidate.bNumber) {
    throw new Error('Candidate identity differs from the retained source identity');
  }
  // The timing rows may be left out only by the tool's recorded finding that timing code is unchanged.
  const required = [...HOST_TESTS, ...(state.timingScope?.timingChanged === false ? [] : CONDITIONAL_HOST_TESTS)];
  for (const id of required) if (!state.requiredHostTests?.includes(id)) {
    throw new Error('Required host matrix cannot be reduced');
  }
  checkFixRows(state);
  checkOwnerDecisions(state);
  for (const override of state.ownerOverrides || []) {
    if (!state.requiredHostTests?.includes(override.testId) || override.candidateId !== state.candidate.id) {
      throw new Error('Owner override is not bound to this candidate');
    }
  }
  checkBoundOwnerOverrides(state);
  checkReconciledEvidence(state);
  for (const [id, expected] of Object.entries(SAFETY_EXPECTED)) {
    if (digest(state.expected?.[id]) !== digest(expected)) throw new Error('Minimum quantitative safety criteria cannot be weakened');
  }
  if (!/^\d{4}-\d{2}-\d{2}$/.test(state.inputs?.date || '')) throw new Error('Release date is required');
}

export function authorization(state, options) {
  if (options.publishApproved !== state.candidate.id) {
    throw new Checkpoint('Public writes require --publish-approved with this exact candidate ID');
  }
}

export function readBudgetPolicy(root) {
  // Re-read at every push/tag/release mutation. Never modify the account budget or dispatch CI here.
  const common = path.join(process.env.HOME || '', '.codex', 'AGENTS.md');
  const texts = [common, path.join(root, 'AGENTS.md')].filter(fs.existsSync).map(file => fs.readFileSync(file, 'utf8'));
  // The shared instructions may keep the policy in one document they link to by absolute path.
  const linked = texts.flatMap(text => [...text.matchAll(/\]\((\/[^)\s]+\.md)\)/g)].map(match => match[1])).filter(fs.existsSync);
  const policy = /GitHub予算|GitHub budget|GitHubは別予算/;
  if (![...texts, ...linked.map(file => fs.readFileSync(file, 'utf8'))].some(text => policy.test(text))) {
    throw new Error('Shared GitHub budget policy is unavailable; publication preflight required');
  }
}
