import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
const read = file => readFileSync(new URL('../juce_shell/src/' + file, import.meta.url), 'utf8');

test('normal APP matching uses an existing tri-state transport observation for no-signal UI', () => {
  const editor = read('PluginEditorReference.cpp') + read('PluginEditorReferenceEntry.cpp');
  const paint = read('HyphaReferenceAppEntryPaint.h');
  const app = read('HyphaReferenceAppEntry.h');
  assert.ok(editor.includes('processorRef.heartbeatLive() ? processorRef.hostTransportReport() : HostTransport::absent'), 'APP editor lacks independent, fresh transport reporting');
  assert.ok(editor.includes('DawView::stopped : DawView::unknown'), 'unknown transport must not become stopped');
  assert.ok(paint.includes('playDaw = tr (dawMatchGuidanceKey())'), 'DAW signal wait still uses the fixed play command');
  assert.ok(/transport == DawPlaybackView::stopped \? MatchAsk::both[\s\S]*case MatchAsk::both: return "Play the DAW and %1";/.test(read('app_compare/AppMatchStatusCopy.h')), 'both missing inputs must not claim that a playing host is stopped');
  assert.ok(app.includes('return hypha::i18n::tr (asksApp() ? app_compare::matchAskKey (matchAsk(), true) : dawMatchGuidanceKey());'), 'voice-over and tooltip must use the same DAW hint');
});

test('completed APP row uses the current editor presentation of initial/rematch and paired JA/EN phrases', () => {
  const editor = read('PluginEditorReference.cpp');
  const paint = read('HyphaReferenceAppEntryPaint.h');
  const app = read('HyphaReferenceAppEntry.h');
  assert.ok(editor.includes('else { referenceAppEntry.noteAcceptedRematchForDisplay (generation, pid); referenceGuideIntent.clear(); }'), 'an accepted in-place rematch must be distinguishable in the editor only');
  assert.ok(!paint.includes('"Initial match"') && (paint.match(/matchCopy\.completedKey\(\)/g) ?? []).length === 4, 'completed rows must not hardcode initial match');
  assert.ok(app.includes('matchCopy.observe (state)') && app.includes('i18n::tr (matchCopy.completedKey())'), 'generation-local observed result must reach accessibility');
  const ja = read('HyphaJapaneseReferenceAbcv.cpp');
  for (const [key, value] of [
    ['Check DAW playback and input', 'DAWの再生と入力を確認します'],
    ['No DAW audio detected for matching', 'DAWの入力音を確認できません'],
    ['Try a clearer DAW passage', 'はっきり鳴る区間を再生します'],
    ['Level rematch complete', '音量を合わせ直しました'],
    ['Level match complete', '音量合わせ完了'],
  ]) assert.ok(ja.includes('{ "' + key + '", u8"' + value + '" }'), key);
});
