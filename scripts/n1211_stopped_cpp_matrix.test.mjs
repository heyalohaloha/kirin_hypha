import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import {test} from 'node:test';

const read = p => readFileSync(new URL('../' + p, import.meta.url), 'utf8');
test('stopped matrix is registered and checks the native gate rather than a simulated start', () => {
  const core = read('juce_shell/src/signal/ProductControllerObserve.h');
  const cpp = read('juce_shell/tests/isolated/StoppedCallbackMatrix.cpp');
  assert.match(core, /freshConfiguredBuffer[\s\S]+sameStoppedProcessingShape \(h, rebound\)/);
  assert.match(cpp, /observeNativeBlock/);
  assert.match(cpp, /freshConfiguredBuffer/);
  assert.match(cpp, /std::array<Host, 8>/);
  assert.match(read('juce_shell/CMakeLists.txt'), /KirinIsolatedStoppedCallbackMatrix StoppedCallbackMatrix/);
  assert.match(read('scripts/test_lightweight_contract.sh'), /n1211_stopped_cpp_matrix/);
});
