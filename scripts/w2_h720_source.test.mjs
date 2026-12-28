import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';import path from 'node:path';
const root=process.env.W2_ROOT || process.cwd(), read=f=>fs.readFileSync(path.join(root,'juce_shell/src',f),'utf8');
test('five second app wait is independent of accepted frame, not DAW permission inference',()=>{
 const s=read('HyphaReferenceAppEntry.h');
 assert.match(s,/appWaitEligible[\s\S]{0,250}! state.appSignal[\s\S]{0,250}5000\.0/);
 assert.match(s,/appWaitingLong[\s\S]*Check playback, app volume and audio permission/);
 assert.match(s,/appWaitHint.reset\(\)/);
});
test('DAW unconfirmed is not no input, active missing app gets first action',()=>{
 const s=read('HyphaReferenceAppEntryPaint.h');
 assert.match(s,/const auto ask = matchAsk\(\);\s*if \(const auto\* wait = app_compare::matchingWaitKey \(ask, dawMatchGuidanceKey\(\)\)\)/);
 assert.match(read('app_compare/AppMatchStatusCopy.h'),/transport == DawPlaybackView::unknown \? MatchAsk::daw : MatchAsk::app;[\s\S]*case MatchAsk::app:\s*return "No audio from %1";/);
 assert.match(s,/silentDaw = ! appSide && ! present && dawPlayback != app_compare::DawPlaybackView::stopped;[\s\S]*?if \(silentDaw\)\s*return tr \(app_compare::dawWithoutSoundKey/);
});
test('stale menu choices get explicit refusal, cancelled menu does not',()=>{
 const s=read('HyphaReferenceAppEntryMenu.h');
 assert.match(s,/case Menu::none: if \(item > 0 && owner->requestUnavailable\)/);
 const e=read('PluginEditorReference.cpp');
 assert.match(e,/Request::busy \? "APP is processing another request/);
 assert.match(e,/APP action unavailable in the current state/);
});
