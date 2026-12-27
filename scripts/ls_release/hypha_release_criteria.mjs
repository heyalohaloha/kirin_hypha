// Release-specific rows and owner decisions; frozen expectations remain unchanged.
import fs from 'node:fs';
import path from 'node:path';
import { HOST_TESTS, DISTRIBUTION_TESTS, POST_TESTS, SAFETY_EXPECTED, readJson, fileFact, checkFacts, digest, Checkpoint } from './hypha_release_contract.mjs';
import { CONDITIONAL_HOST_TESTS } from './release_scope.mjs';
import { LIGHT_FIX_ROWS_SCHEMA, BASELINE_SCOPE, lightPolicy, checkBaseline, applicableHost } from './hypha_release_light_policy.mjs';
export { LIGHT_FIX_ROWS_SCHEMA } from './hypha_release_light_policy.mjs';

export const FIX_ROWS_SCHEMA = 'hypha-release-fix-rows-v2';
export const OWNER_DECISION_SCHEMA = 'hypha-owner-acceptance-decision-v1';
export const OWNER_DEFERRED = 'OWNER_DEFERRED';
// A host row may demand kinds of retained evidence; its result needs each kind with a path and sha256.
export const EVIDENCE_KINDS = ['audio', 'screen', 'binary'];
// One host row per release walks every Pro Tools transition, changed or not; it names no promise.
export const FULL_TRANSITIONS = 'full-transitions';
export const REQUIRED_DAWS = ['Studio One', 'Logic Pro', 'REAPER', 'Pro Tools', 'Cubase', 'Ableton Live', 'Cakewalk', 'Bitwig'];
const dawKey = value => value.toLowerCase().replace(/\s+/g, '');
const dawAliases = new Map([['logic', 'Logic Pro'], ['live', 'Ableton Live'],
  ['cakewalkbybandlab', 'Cakewalk'], ['cakewalksonar', 'Cakewalk'], ['sonar', 'Cakewalk']]);
const canonicalDaw = value => dawAliases.get(dawKey(value)) || REQUIRED_DAWS.find(daw => dawKey(daw) === dawKey(value));
const shippingStep = 'Test shipping source contract';
export const CI_ORACLES = {
  'pair-recovery-parity': { checks: [
    { job: 'release source rust (macos)', step: shippingStep },
    { job: 'release source ffi (macos)', step: shippingStep }],
    tests: ['measurement_pair_recovery', 'parity', 'pairing_candidates'] },
  'editor-surface-render': { checks: [
    ...[1, 2, 3, 4].map(n => ({ job: `release source native${n} (macos)`, step: shippingStep }))],
    tests: ['kirin_editor_surface_product', 'kirin_ui_render_contract'] },
  'editor-reachability': { checks: [
    ...[1, 2, 3, 4].map(n => ({ job: `release source native${n} (macos)`, step: shippingStep }))],
    tests: ['kirin_editor_surface_product'] },
  'Windows-installer-lifecycle': { checks: [
    { job: 'windows VST3 preflight', step: 'Verify Windows installer install, same-version reinstall, signatures, and uninstall' },
    { job: 'windows VST3 preflight', step: 'Validate local PRE/POST Blind and complete product flow' },
    { job: 'windows VST3 preflight', step: 'Validate live PRE/POST compare correspondence' },
    { job: 'windows VST3 preflight', step: 'Validate REAPER LISTEN contracts and product flow' }],
    tests: ['scripts/windows/verify-installer.ps1', 'kirin_editor_surface_product',
      'kirin_live_compare_correspondence', 'kirin_reaper_listen_mono_product', 'kirin_reaper_listen_stereo_product'] },
};
const text = value => typeof value === 'string' && value.trim().length > 0;
export const hostTestIds = state => [...state.requiredHostTests,
  ...(state.fixRows?.rows || []).filter(row => row.kind === 'host').map(row => row.id)];

// The promises of a release are the list items of the English release notes (before the first
// `---`): `-`, `*`, `+` or numbered, at any indent, with continuation lines joined.
export function notePromises(file) {
  if (!file || !fs.statSync(file, { throwIfNoEntry: false })?.isFile()) return null;
  const english = fs.readFileSync(file, 'utf8').replace(/^\uFEFF/, '').split(/^ {0,3}(?:-{3,}|\*{3,}|_{3,})\s*$/m)[0];
  const promises = [];
  let open = false;
  for (const line of english.split(/\r?\n/)) {
    const item = line.match(/^\s*(?:[-*+]|\d+[.)])\s+(.+?)\s*$/);
    if (item) { promises.push(item[1]); open = true; }
    // Markdown continues an item on any following non-blank line (indented or not) until a blank line or heading.
    else if (open && /\S/.test(line) && !/^ {0,3}#{1,6}([ \t]|$)/.test(line)) promises[promises.length - 1] += ` ${line.trim()}`;
    else open = false;
  }
  return promises;
}

// platformSensitive entries are the promise itself or { promise, reason }.
function sensitivePromises(spec, promises) {
  const list = Object.hasOwn(spec, 'platformSensitive') ? spec.platformSensitive : [];
  const names = Array.isArray(list) ? list.map(entry => (typeof entry === 'string' ? entry
    : entry && Object.keys(entry).sort().join() === 'promise,reason' && text(entry.reason) ? entry.promise : null)) : [null];
  if (names.some(promise => !text(promise) || !promises.includes(promise)) || new Set(names).size !== names.length) {
    throw new Error('platformSensitive must list distinct promises from the release notes');
  }
  return names;
}

// The checklist is a JSON file { "items": [...] } beside the fix rows; its hash and item count are bound.
function checkFullTransitions(row, daw, file) {
  const list = row.checklist, count = row.expected.itemsWithResult;
  if (daw !== 'Pro Tools' || Object.hasOwn(row, 'promise') || Object.hasOwn(row, 'promises')
      || !text(list?.path) || !/^[0-9a-f]{64}$/.test(list.sha256 || '') || !Number.isInteger(count) || count < 1) {
    throw new Error(`Fix row ${row.id}: full transitions need Pro Tools, no promise, a checklist path and sha256, and expected.itemsWithResult`);
  }
  const fact = fileFact(path.resolve(path.dirname(file), list.path));
  let items; try { items = readJson(fact.path).items; } catch {}
  if (fact.sha256 !== list.sha256 || !Array.isArray(items) || items.some(item => !text(item))
      || new Set(items).size !== items.length || items.length !== count) {
    throw new Error(`Fix row ${row.id}: checklist hash or item count differs`);
  }
}

// Every promise needs a host row for each required DAW. A host
// row names the DAW, the format(s) and the chain it runs. Checked at --init and on every stage.
export function fixRows(file, candidate, reserved = HOST_TESTS, notes = '') {
  const spec = readJson(file);
  const light = spec.schema === LIGHT_FIX_ROWS_SCHEMA;
  if ((!light && spec.schema !== FIX_ROWS_SCHEMA) || spec.release !== candidate.version || !Array.isArray(spec.rows)) {
    throw new Error('Fix rows must name this release with the supported schema');
  }
  const promises = notePromises(notes);
  if (!promises) throw new Error('Fix rows need the release notes whose promises they prove');
  const sensitive = sensitivePromises(spec, promises);
  let fullTransitions = 0;
  const seen = new Set([...HOST_TESTS, ...CONDITIONAL_HOST_TESTS, ...DISTRIBUTION_TESTS, ...POST_TESTS, ...reserved]);
  const coverage = new Map();
  for (const row of spec.rows) {
    if (!/^[a-zA-Z0-9][a-zA-Z0-9._/-]{0,95}$/.test(row.id || '') || seen.has(row.id)
        || !['host', 'ci'].includes(row.kind) || (row.depth !== 'deep'
          && !(light && row.scope === BASELINE_SCOPE && row.depth === 'baseline'))
        || !Array.isArray(row.hosts) || row.hosts.some(host => !text(host))
        || (row.kind === 'host' && (!row.hosts.length || !text(row.daw) || !text(row.chain))) || !text(row.oracle)
        || (row.kind === 'ci' && !Object.hasOwn(CI_ORACLES, row.oracle))
        || !row.expected || typeof row.expected !== 'object' || Array.isArray(row.expected)
        || Object.keys(row.expected).length === 0) {
      throw new Error('Fix row needs a unique id, kind, hosts, DAW and chain (host), deep oracle and expected values');
    }
    const full = row.kind === 'host' && row.scope === FULL_TRANSITIONS;
    const baseline = light && row.scope === BASELINE_SCOPE;
    if (baseline) checkBaseline(row);
    if ((Object.hasOwn(row, 'scope') && !full && !baseline) || (row.kind === 'host' && row.expected.newIssues !== 0)
        || (Object.hasOwn(row, 'evidence') && (row.kind !== 'host' || !Array.isArray(row.evidence) || !row.evidence.length
          || row.evidence.some(kind => !EVIDENCE_KINDS.includes(kind)) || new Set(row.evidence).size !== row.evidence.length))) {
      throw new Error(`Fix row ${row.id}: host rows expect newIssues 0; scope and evidence kinds must be known`);
    }
    const names = full || baseline ? [] : row.kind === 'host' && Object.hasOwn(row, 'promises') ? row.promises : [row.promise];
    if (full) fullTransitions += 1;
    else if (!baseline && ((Object.hasOwn(row, 'promises') && (row.kind !== 'host' || Object.hasOwn(row, 'promise')))
        || !Array.isArray(names) || !names.length || names.some(name => !text(name))
        || new Set(names).size !== names.length || names.some(name => !promises.includes(name)))) {
      throw new Error(`Fix row ${row.id} names no promise of the release notes`);
    }
    if (row.kind === 'host') {
      const daw = canonicalDaw(row.daw);
      if (!daw) throw new Error(`Fix row ${row.id} names an unknown DAW: ${row.daw}`);
      if (!['macos', 'windows'].includes(row.os)) throw new Error(`Fix row ${row.id} needs os macos or windows`);
      if (row.hosts.some(host => host.split('/')[0].toLowerCase() !== row.os)) {
        throw new Error(`Fix row ${row.id} hosts OS must match ${row.os}`);
      }
      if (daw === 'Logic Pro' && row.os !== 'macos') throw new Error(`Fix row ${row.id}: Logic Pro requires macos`);
      if (daw === 'Cakewalk' && row.os !== 'windows') throw new Error(`Fix row ${row.id}: Cakewalk requires windows`);
      if (daw === 'Bitwig' && row.hosts.some(host => host.split('/')[2]?.toUpperCase() !== 'VST3')) {
        throw new Error(`Fix row ${row.id}: Bitwig requires VST3`);
      }
      if (light && new Set(row.hosts).size !== row.hosts.length) throw new Error('Duplicate light host format');
      if (light && row.hosts.some(host => !/^(macOS\/x86_64|Windows\/x64)\/(AU|VST3|AAX)$/.test(host)
          || !applicableHost(daw, row.os, host.split('/')[2]))) {
        throw new Error('Light host rows need known shipping platform and format');
      }
      if (full) checkFullTransitions(row, daw, file);
      for (const promise of names) {
        if (!coverage.has(promise)) coverage.set(promise, new Map());
        const daws = coverage.get(promise);
        if (!daws.has(daw)) daws.set(daw, new Set());
        const systems = daws.get(daw);
        if (systems.has(row.os) || (systems.size && !sensitive.includes(promise)
            && !(light && spec.impact?.some(item => item.promise === promise && item.scope === 'platform')))) {
          throw new Error(`Promise ${promise} is already verified in ${daw}`);
        }
        systems.add(row.os);
      }
    }
    seen.add(row.id);
  }
  const namesPromise = (row, promise) => row.promise === promise || row.promises?.includes(promise);
  const unproved = promises.find(promise => !spec.rows.some(row => namesPromise(row, promise)));
  if (unproved) throw new Error(`Release-note promise has no acceptance row: ${unproved}`);
  const missingHost = promises.find(promise => !spec.rows.some(row => row.kind === 'host' && namesPromise(row, promise)));
  if (missingHost) throw new Error(`Release-note promise has no real-host acceptance row: ${missingHost}`);
  for (const promise of promises) {
    for (const daw of light ? [] : REQUIRED_DAWS) {
      if (!coverage.get(promise)?.has(daw)) throw new Error(`Release-note promise is not verified in ${daw}: ${promise}`);
    }
    if (sensitive.includes(promise)) {
      for (const os of ['macos', 'windows']) {
        if (![...coverage.get(promise).values()].some(systems => systems.has(os))) {
          throw new Error(`Release-note promise may differ by OS and is not verified on ${os}: ${promise}`);
        }
      }
    }
  }
  if (light) lightPolicy(spec, candidate, promises, REQUIRED_DAWS, canonicalDaw, sensitive);
  if (!light && fullTransitions !== 1) throw new Error('Fix rows need exactly one Pro Tools full-transitions row');
  return { rows: spec.rows, decision: fileFact(file), ...(light ? { schema: spec.schema } : {}) };
}

// Re-read on every stage and on --bind-publication: the current notes may not promise anything
// the bound rows do not prove (changing a promise needs new rows from --init).
export function checkFixRows(state) {
  if (!state.fixRows) {
    const promised = notePromises(state.inputs?.notes);
    if (promised?.length) throw new Error(`Release-note promise has no acceptance row: ${promised[0]}`);
    return;
  }
  checkFacts([state.fixRows.decision]);
  const actual = fixRows(state.fixRows.decision.path, state.candidate, state.requiredHostTests, state.inputs?.notes);
  if (digest(actual) !== digest(state.fixRows)) throw new Error('Bound fix rows changed');
  for (const row of actual.rows) {
    if (digest(state.expected[row.id]) !== digest(row.expected)) throw new Error('Fix row expected values changed');
  }
}

function ownerDecision(file, state) {
  const spec = readJson(file);
  const ids = new Set([...hostTestIds(state), ...(state.fixRows?.rows || []).map(row => row.id)]);
  if (!state.freeze?.sha256 || spec.schema !== OWNER_DECISION_SCHEMA
      || spec.release !== state.candidate.version || spec.candidateId !== state.candidate.id
      || !Array.isArray(spec.rows) || spec.rows.length === 0) {
    throw new Error('Owner decision must name this frozen release and candidate');
  }
  const seen = new Set();
  for (const row of spec.rows) {
    if (!ids.has(row.id) || Object.hasOwn(SAFETY_EXPECTED, row.id) || seen.has(row.id)
        || !text(row.reason) || !text(row.resumeCondition) || !text(row.releaseNote)) {
      throw new Error('Owner deferred row needs a unique eligible id, reason, resume condition and release note');
    }
    seen.add(row.id);
  }
  return { candidateId: state.candidate.id, bindingSha256: state.freeze.sha256,
    rows: spec.rows, decision: fileFact(file) };
}

export function checkOwnerDecisions(state) {
  const seen = new Set();
  for (const bound of state.ownerDecisions || []) {
    checkFacts([bound.decision]);
    if (digest(ownerDecision(bound.decision.path, state)) !== digest(bound)) throw new Error('Bound owner decision changed');
    for (const row of bound.rows) {
      if (seen.has(row.id)) throw new Error('Owner decision names a row twice');
      seen.add(row.id);
    }
  }
}

export function bindOwnerDecisions(state, files) {
  checkOwnerDecisions(state);
  const decisions = [...(state.ownerDecisions || [])];
  for (const file of files) {
    const bound = ownerDecision(file, state);
    if (!decisions.some(old => digest(old) === digest(bound))) decisions.push(bound);
  }
  const proposed = { ...state, ownerDecisions: decisions };
  checkOwnerDecisions(proposed);
  state.ownerDecisions = decisions;
}

export function deferredRow(state, id) {
  checkOwnerDecisions(state);
  const decision = state.ownerDecisions?.find(bound => bound.rows.some(row => row.id === id));
  return decision ? { ...decision.rows.find(row => row.id === id), decision: decision.decision } : null;
}

// The evidence kind a host row demands and its result lacks (each needs a path and sha256), or undefined.
export function missingEvidenceKind(state, id, evidence) {
  const row = state.fixRows?.rows.find(row => row.id === id);
  return (row?.evidence || []).find(kind => !evidence.some(item => item?.kind === kind
    && text(item.path) && /^[0-9a-f]{64}$/.test(item.sha256 || '')));
}

export function ciFixRows(state) {
  return (state.fixRows?.rows || []).filter(row => row.kind === 'ci').map(row => {
    const deferred = deferredRow(state, row.id);
    if (deferred) return { id: row.id, result: OWNER_DEFERRED, ...deferred };
    if (digest(row.expected) !== digest({ passed: true })) {
      throw new Checkpoint('CI quantitative fix row needs measured oracle evidence');
    }
    const oracle = state.stages.ci?.evidence?.oracles?.find(oracle => oracle.name === row.oracle);
    if (!oracle || !oracle.checks.length || oracle.checks.some(check => check.conclusion !== 'success')) {
      throw new Error('CI fix row has no verified oracle evidence');
    }
    return { id: row.id, result: 'PASS', oracle: row.oracle, expected: row.expected };
  });
}
