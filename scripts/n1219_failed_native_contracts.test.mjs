import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import {test} from 'node:test';
const read = p => readFileSync(new URL('../'+p, import.meta.url), 'utf8');
test('surface keeps meaning while spelling and failure line become diagnosable',()=>{
  const x=read('juce_shell/tests/measure_surface_contract_test.cpp');
  assert.match(x,/compactBlockText \(logicCallback\).containsIgnoreCase \("empty instrument track"\)/);
  assert.match(x,/strip.contains \("Audio > Device"\)/);
  assert.match(x,/Measure surface contract line %d failed/);
});
test('an explicit image dismissal may restore only its own visible focused peer, while stale saves stay barred',()=>{
  const x=read('juce_shell/src/HyphaLiveBlindComponent.cpp');
  assert.match(x,/if \(ownsResult\) namesRemembered = rememberNames/);
  assert.match(x,/userClosed && isShowing\(\) && peer && peer->isFocused\(\)[\s\S]+getCurrentlyFocusedComponent\(\) == nullptr/);
  assert.match(read('juce_shell/src/HyphaBlindScreen.cpp'), /button->hasKeyboardFocus \(true\)\) return true/);
});
test('fixture path aliases do not weaken outside-root checks or the real-storage comparison',()=>{
  const x=read('juce_shell/tests/TestPathBudget.h');
  assert.match(x,/std::filesystem::canonical[\s\S]+auditEntryWithPhysicalParent[\s\S]+relative.rfind \("\.\.\/", 0\) == 0/);
  assert.match(read('scripts/native_storage_guard.mjs'),/verify\(baseline.before, roots\);/);
  assert.match(read('juce_shell/CMakeLists.txt'),/target_link_libraries\(KirinIsolatedStoppedCallbackMatrix PRIVATE juce::juce_core/);
});
