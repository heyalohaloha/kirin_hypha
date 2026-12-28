import { readFileSync } from 'node:fs';
import test from 'node:test';
import assert from 'node:assert/strict';

const guide = readFileSync('docs/manual/ab_compare.md', 'utf8').replace(/\s+/g, ' ');

test('A/B manual distinguishes proof of drainage from the meter recovery deadline', () => {
  assert.match(guide, /four seconds of settling playback start \*\*after\*\* the current chain proves that input has passed B/i);
  assert.match(guide, /ten seconds after END, the meters can start a new measurement window/i);
  assert.match(guide, /ten.second deadline does \*\*not\*\* prove the remaining comparison audio has cleared/i);
  assert.match(guide, /PRE alignment still waits until the chain verifies that audio has drained and four seconds of normal playback have settled/i);
});

test('A/B guide still covers explicit placement, no restored playback and ordinary offline limits', () => {
  assert.match(guide, /PRE1 → A → PRE2 → B → POST/);
  assert.match(guide, /reopening a saved session does not restart A\/B/i);
  assert.match(guide, /placement confirmation, not automatic routing detection/i);
  assert.match(guide, /immediate offline render can include that retained history/i);
});


test("A/B deadline recovers meters; it is not alone evidence for Record or content learning", () => {
    { const x=readFileSync(new URL("../juce_shell/src/CandidateCompareMenu.h",import.meta.url),"utf8"); for (const s of ["chainWatchMenuTicket = processorRef.restoreOrPairTicket()", "ticket != safe->processorRef.restoreOrPairTicket()"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/live_compare/CandidateProcessorControl.h",import.meta.url),"utf8"); for (const s of ["candidateMeasurementIsolated() || isRecording()", "CandidateProcessorState::returnLimitNanos"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/live_compare/CandidateProcessorState.h",import.meta.url),"utf8"); for (const s of ["returnLimitNanos = 10'000'000'000ull"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/live_compare/CandidateReturn.h",import.meta.url),"utf8"); for (const s of ["Without PRE2's receipt", "candidateReturnDrainFrames", "Withdrawal is final.", "seek or loop wrap"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorState.cpp",import.meta.url),"utf8"); for (const s of ["liveCompare.authority.restoringState()"]) assert.ok(x.includes(s), s); }
});

test('N1061 offline A/B refuses before reading a PRE without retiring an existing return', () => {
    const src=readFileSync(new URL('../juce_shell/src/live_compare/CandidateProcessorControl.h', import.meta.url),'utf8');
    const start=src.slice(src.indexOf('::startCandidateCompare ('),src.indexOf('auto mapping ='));
    assert.match(start,/if \(candidateReturning\(\)\) return StartResult::returnPending;\s*if \(isNonRealtime\(\)\) return StartResult::offlineRender;/);
    assert(start.indexOf('return StartResult::offlineRender') < start.indexOf('observer->prepare'));
    assert(start.indexOf('return StartResult::offlineRender') < start.indexOf('state.selectedPre ='));
});
