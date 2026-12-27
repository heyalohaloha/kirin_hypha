import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import {test} from 'node:test';
const read = p => readFileSync(new URL('../juce_shell/src/' + p, import.meta.url), 'utf8');
test('the finished APP helper can wait again, but not when it still owes the normal DAW return', () => {
  const svc = read('app_compare/PostHelperMacService.cpp');
  const owner = read('app_compare/PostHelperMacProductOwner.h');
  assert.match(svc, /if \(awaitCommand && ! firstCommand.wait\(\)\)/);
  assert.match(svc, /if \(liveChanged\) firstCommand.hostStateChanged\(\)/);
  assert.match(svc, /if \(! awaitCommand\)\s+std::this_thread::sleep_for/);
  // The second chooser beside a kept comparison (and its short notice) also keeps the worker awake.
  assert.match(owner, /child != nullptr \|\| replacement.busy\(Replacement::Clock::now\(\)\),\s+state.phase == PostAppSnapshot::Phase::idle,\s+state.pendingReturnEpoch != 0/);
});
test('visible VU timer and hidden wake are not slowed by APP wait', () => {
  assert.match(read('PluginEditorLifecycle.cpp'), /intervalMs \(showing, editorPresentationHz\)/);
  assert.match(read('EditorPresentationPoll.h'), /return showing \|\| visibleMs >= 80 \? visibleMs : 80;/);
});
