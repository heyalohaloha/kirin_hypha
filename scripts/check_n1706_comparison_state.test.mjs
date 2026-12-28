import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
const paths={
 levels:'juce_shell/src/HyphaReferenceAppLevels.h',presentation:'juce_shell/src/app_compare/AppMatchPresentation.h',
 menu:'juce_shell/src/HyphaCompareMenuItems.h',labels:'juce_shell/src/HyphaJapaneseReference.cpp',
 render:'juce_shell/src/HyphaReferenceAppEntryPaint.h',entry:'juce_shell/src/HyphaReferenceAppEntry.h'};
function verify(s){
 const {levels,presentation,menu,labels,render,entry}=s;
 assert.ok(levels.includes('At match: still %1 dB quieter') && levels.includes('APP gain at match: %1 dB'));
 assert.ok(!levels.includes('Initial APP gain') && !levels.includes('Initial gap'));
 assert.match(levels,/if \(! app_compare::hasAcceptedInitialShortfall \(state\)\) return \{\};/);
 assert.match(presentation,/state\.originalWindowTicksPerSource == matchWindowTicks[\s\S]{0,180}state\.matchShortfallDb > 0\.5f/);
 assert.match(presentation,/const auto db = state\.peakShortfallDb;\s*if \(db > 0\.5f\)/);
 assert.match(presentation,/facts\.generation != state\.generation/);
 assert.ok(menu.includes('if (! mayRematch || ! mayChoose) items.addSectionHeader (hypha::i18n::tr ("Follow the comparison status first."))'));
 assert.ok(menu.includes('"End comparison (return to DAW)"'));
 assert.ok(labels.includes('音量合わせ時：アプリが %1 dB 小さいままです。') && labels.includes('音量合わせ時の補正：%1 dB'));
 for(const early of ['if (state.phase == Phase::idle)','returnPhaseDisplayKey (state)','if (state.phase == Phase::ready)']){
  const a=render.indexOf(early), b=render.indexOf('matchCopy.completedKey()');assert.ok(a>=0&&b>=0&&a<b);
 }
 assert.ok(entry.includes('more.setTitle (menuTitle)') && entry.includes('more.setDescription (more.getTooltip())'));
 assert.match(entry,/more\.setTooltip \(active\(\) \? options : hypha::i18n::tr \(AppEndedNotice::offers \(state\) \? \"Close this notice and return to REFERENCE\.\" : compareMenuRefusal \(state\)\)\)/);
}
const source=Object.fromEntries(Object.entries(paths).map(([key,p])=>[key,read(p)]));
test('completed match amount and disabled compare menu actions remain distinct from initial match',()=>verify(source));
test('old claim, stale peak fact, missing threshold and accessible refusal cannot pass',()=>{
 const mutations=[['levels','At match: still %1 dB quieter','Initial gap'],['presentation','state.matchShortfallDb > 0.5f','state.matchShortfallDb > 0.0f'],
 ['presentation','facts.generation != state.generation','false'],['presentation','if (db > 0.5f)','if (db > 0.0f)'],
 ['entry','more.setDescription (more.getTooltip())','more.setDescription (options)']];
 for(const [key,from,to] of mutations){assert.ok(source[key].includes(from));assert.throws(()=>verify({...source,[key]:source[key].replace(from,to)}));}
});
