import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';

// Whether a stopped AUTO list can continue is judged twice: C++ decides whether to
// offer it, Rust whether the parked list fits the new trial. They must agree.
const read = (path) => readFileSync(new URL(`../${path}`, import.meta.url), 'utf8');
const members = read('juce_shell/src/SignalProcessorMembers.h');
const observe = read('juce_shell/src/signal/ProductControllerObserve.h');
const offer = read('juce_shell/src/signal/ProductAutoContinuation.h');
const resume = read('crates/kirin_hypha_ffi/src/measure_product_resume.rs');
const fits = resume.slice(resume.indexOf('fn fits('), resume.indexOf('pub(in super::super) fn adopt('));

test('neither side asks for the same topology number', () => {
  const shape = members.match(/struct AutoShape \{[^\n]*\n[^\n]*\n/)[0];
  assert.doesNotMatch(shape, /topology/);
  assert.match(observe, /autoShapeNow = \{ h\.deviceIdentity, [^}]*e\.route[^}]*\};/);
  assert.doesNotMatch(fits, /\.topology\b|a\.topology|b\.topology|, (a|b)\.topology/);
});

test('both sides still ask for the same route, device, buffer, rate and list', () => {
  assert.match(members, /device == o\.device && route == o\.route/);
  assert.match(fits, /a\.route == b\.route/);
  assert.match(fits, /x\.device_identity == y\.device_identity/);
  assert.match(offer, /now\.sampleRate == [^\n]*sampleRate/);
  assert.match(offer, /now\.buffer == [^\n]*buffer/);
  assert.match(fits, /\(x\.rate, x\.buffer, x\.channels, x\.precision\)/);
  assert.match(offer, /autoPlanPreference\(\) == autoListPlan && autoShapeNow == autoListShape/);
  assert.match(resume, /plan != kept\.session\.list\(\)/);
});
