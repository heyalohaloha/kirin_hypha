import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import {test} from 'node:test';
const read = p => readFileSync(new URL('../'+p, import.meta.url), 'utf8');
test('same-instance callback lifecycle regression is independently registered', () => {
  const body = read('juce_shell/tests/isolated/StoppedCallbackLifecycle.cpp');
  assert.match(body, /stopped.clockEpoch != old.clockEpoch/);
  assert.match(body, /facts.transport = 2/);
  assert.match(read('juce_shell/CMakeLists.txt'), /KirinIsolatedStoppedCallbackLifecycle StoppedCallbackLifecycle/);
  assert.match(read('scripts/test_lightweight_contract.sh'), /n1211_stopped_lifecycle/);
});
