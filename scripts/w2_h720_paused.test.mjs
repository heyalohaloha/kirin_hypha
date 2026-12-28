import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';import path from 'node:path';
const root=process.env.W2_ROOT || process.cwd(),read=f=>fs.readFileSync(path.join(root,'juce_shell/src',f),'utf8');
test('actual paused APP case can get the five-second notice too',()=>{
 const s=read('HyphaReferenceAppEntry.h');
 assert.match(s,/appWaitEligible = state.twoMix && state.hostLive\s*&& \(matching\(\) \|\| \(state.phase == Phase::matching && state.matchPaused\)\) && matchAsk\(\) == app_compare::MatchAsk::app/);
});
test('paused display does not promise restart without confirmed app audio',()=>{
 const s=read('HyphaReferenceAppEntryPaint.h');
 assert.match(s,/detail = named \(app_compare::pausedLineKey \(matchAsk\(\), dawPlayback, state\.dawTicks\)\);/);
 const copy=read('app_compare/AppMatchStatusCopy.h').split('constexpr const char* pausedLineKey')[1].split('constexpr const char* matchingWaitKey')[0];
 assert.match(copy,/case MatchAsk::app:\s*return "Check app playback and volume, then press %1\./,'the page line checks the app first, then names the press');
 assert.match(copy,/case MatchAsk::none: break;\s*\}\s*return "Press %1 to restart matching";/,'only when nobody has to play');
});
