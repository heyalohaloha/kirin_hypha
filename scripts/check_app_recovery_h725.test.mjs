import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';import path from 'node:path';
const root=process.env.W2_ROOT ?? new URL('..',import.meta.url).pathname;const read=f=>fs.readFileSync(path.join(root,'juce_shell/src',f),'utf8');
test('new match copy follows route loss only after return confirmed',()=>{
 const a=read('HyphaReferenceAppEntry.h'),b=read('HyphaReferenceAppEntryPaint.h');
 assert.match(a,/routeRecoveryMatchKey \(state.reason, returningToDaw\(\)\)/);
 assert.match(b,/routeRecoveryMatchKey \(why, returningToDaw\(\)\)/);
 assert.match(read('app_compare/AppRouteRecoveryCopy.h'),/!returning && requiresFreshMatchAfterRouteLoss/);
});
test('new reason is localized and uses reselect then rematch, not automatic restart',()=>{
 assert.match(read('HyphaJapaneseAppReasonEntries.h'),/アプリを再選択し、音量を合わせ直します。/);
 assert.doesNotMatch(read('app_compare/AppRouteRecoveryCopy.h'),/requestPostApp|startProduct|permissionGranted/);
});
