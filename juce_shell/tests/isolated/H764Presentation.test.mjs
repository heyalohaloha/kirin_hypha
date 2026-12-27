import {test} from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const read=f=>fs.readFileSync(new URL('../../src/'+f,import.meta.url),'utf8');
const entry=read('HyphaReferenceAppEntry.h'),paint=read('HyphaReferenceAppEntryPaint.h'),
 layout=read('HyphaReferenceAppEntryLayout.h'),levels=read('HyphaReferenceAppLevels.h'),
 copy=read('app_compare/AppMatchStatusCopy.h'),model=read('app_compare/AppMatchPresentation.h'),
 ja=read('HyphaJapaneseReference.cpp');
test('no raw monitorLimited decides the protection, rail, or initial amount',()=>{
 for(const s of [entry,paint,levels,copy,model])assert.doesNotMatch(s,/\.monitorLimited/);
 assert.match(model,/! facts\.peakLossValid \|\| facts\.epoch == 0 \|\| facts\.generation != state\.generation/);
 assert.match(entry,/row\.protection\.emphasize/);
 assert.match(copy,/protection\.levelKey != nullptr/);
});
test('one producer-valid cached view drives paint rail tooltip and accessibility',()=>{
 assert.match(entry,/display \(const Snapshot& snapshot, app_compare::AppProtectionFacts protectionFacts = \{\}\)/);
 assert.match(layout,/display \(snapshot, protectionFacts\)/);
 assert.match(entry,/protection = protectionHistory\.observe \(state, dawPlayback, protectionFacts/);
 assert.match(entry,/app_levels::protectionDescription \(protection\)/);
 assert.match(entry,/app\.setTooltip \(appDetail\);/);
 assert.match(entry,/app\.setTitle \(i18n::tr \("APP: %1"\)\.replace \("%1", anew != nullptr \? i18n::tr \(anew\) : appDetail\)\)/);
 assert.match(entry,/auto appDescription = appDetail/);
 assert.match(entry,/app\.setDescription \(appDescription \+ app_levels::currentAmountDescription/);
 assert.match(paint,/app_levels::present \(state, protection,/);
 assert.match(levels,/detail = protection\.reasonKey \? tr \(protection\.reasonKey\)/);
 assert.match(levels,/protection\.nextKey\) detail \+=/);
});
test('initial historic shortage remains separate and narrow prioritizes one step',()=>{
 assert.match(model,/hasAcceptedInitialShortfall/);
 assert.match(levels,/if \(deficit\) title = level;/);
 assert.match(levels,/initialGainAtShortfallText/);
 assert.match(entry,/initialDeficit\.isNotEmpty\(\)/);
 assert.match(paint,/return message \(protection\.nextKey \? tr \(protection\.nextKey\)/);
 assert.match(paint,/appProtectionActionNeedsOwnLine \(protection, area\.getHeight\(\), required\)/);
 assert.match(paint,/return message \(tr \(protection\.nextKey\)\)/);
 assert.match(ja,/アプリの音量を下げて、音量を合わせ直します。/);
 assert.match(ja,/大きい所を %1 dB 下げています。/);
 assert.match(ja,/耳を守るため、\+10 LU で停止しています。/);
});
