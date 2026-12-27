import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const app = name => readFileSync(new URL('../juce_shell/src/app_compare/' + name, import.meta.url), 'utf8');

// The C++ cases use the shared decisions; these tie both owners to them.
test('Windows owner keeps the picked app over its own capture timeout and drops it on an explicit end', () => {
  const owner = app('PostAppWinProductOwner.h');
  assert.match(owner, /action != PostAppAction::listenA && action != PostAppAction::listenApp\) resume\.forget\(\)/);
  assert.match(owner, /winTimeoutKeepsChoice \(ending, reading\.load\(\), twoMix\(\)\)\)\s*resume\.keep \(selected, \{ armedHostGeneration, epoch \},\s*commands\.listening\(\) \|\| route\.everHeard \(epoch\), Clock::now\(\)\);\s*return fail \(Event::timedOut\)/);
  assert.match(owner, /resume\.take \(Clock::now\(\), \{ host\.hostFormatGeneration, epoch \}\)[\s\S]*beginChoice \(std::move \(again\)\)/);
  // A changed DAW format is judged before the ended capture can keep anything.
  assert.match(owner, /if \(hostFormatChanged\(\)\) failHostFormat\(\);[^\n]*\n\s*else completeCapture\(\);/);
  assert.match(owner, /if \(resume\.pending\(\)\) winShowKeptChoice \(state\)/);
});

test('Mac owner waits through a quiet app and a stopped DAW until APP was heard', () => {
  const owner = app('PostHelperMacProductOwner.h');
  assert.match(owner, /macHostSilenceEndsComparison\(facts\.hostLive,\s*commands\.listening\(\) \|\| route\.everHeard\(lastEpoch\)\)/);
  assert.match(owner, /! facts\.hostLive \|\| child->enableApprovedAudition/);
  assert.match(owner, /facts\.hostLive && ! commands\.listening\(\) && commands\.armedCurrentSource\(lastEpoch\)[\s\S]*child->enableApprovedAudition/);
  assert.match(app('PostHelperMacWorkerSession.h'), /macNativeStartExpired\(/);
  assert.doesNotMatch(app('PostHelperMacWorkerSession.h'), /nativeStartDeadline/);
});
