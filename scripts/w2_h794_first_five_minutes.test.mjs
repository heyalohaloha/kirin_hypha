import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
// 行数の分けで移った字は、取り込む先の *Entries.h も一緒に読む。
const src=p=>{const s=read('juce_shell/src/'+p);return s+[...s.matchAll(/#include "(\w+Entries\.h)"/g)].map(m=>read('juce_shell/src/'+m[1])).join('');};
const phrases=[
 ['HyphaPairLabels.h','HyphaJapaneseMenus.cpp','To compare, put PRE before processing and select it in POST.','比較するには処理前にPREを挿し、POSTで選択します。'],
 ['HyphaMeasureLive.h','HyphaJapaneseObservatory.cpp','POST can measure alone. To compare, choose PRE above; if none is listed, add PRE before POST.','POSTだけでも測定できます。比較するには上でPREを選択します。一覧になければPOSTの手前にPREを挿します。'],
 ['HyphaMeasureLive.h','HyphaJapaneseObservatory.cpp','Waiting for PRE. Play its track or reselect PRE.','PREの音を待っています。トラックを再生するか、PREを再選択します。'],
 ['HyphaComparisonPresentation.h','HyphaJapaneseObservatory.cpp','To compare, add PRE before processing and choose it.','比較するには処理前にPREを挿し、選択します。'],
];
test('four existing routes give a concrete next action with exact Japanese text',()=>{
 for (const [s,d,en,ja] of phrases){assert.ok(src(s).includes('"'+en+'"'));assert.ok(src(d).includes('{ "'+en+'", u8"'+ja+'" }'));}
});
test('local reading and pair admission remain distinct',()=>{
 const s=src('HyphaMeasureLive.h');
 assert.match(s,/soundState == KIRIN_MEASURE_SOUND_NO_PAIR \|\| pairStatus == KIRIN_PAIR_STATUS_UNPAIRED\)\s*return \{ local, false,/);
 assert.match(s,/pairStatus != KIRIN_PAIR_STATUS_PAIRED\)\s*return \{ local, false,/);
 assert.match(s,/soundState == KIRIN_MEASURE_SOUND_READY && sound.count > 0/);
 assert.match(src('PluginEditorLifecycle.cpp'),/if \(reading.local\) summary = "POST "/);
 assert.match(src('PluginEditorMenu.cpp'),/if \(choicesComplete && isPost && ! informationBlockedByBlind\(\)\)\s*menu.addSectionHeader/);
 assert.match(src('PluginEditorOperations.cpp'),/canRequestProductStart/);
});
test('the initial guide follows POST alone, paired readings, then stopped measurement safely',()=>{
 const s=read('README.md');
 const a=s.indexOf('Insert **POST Kirin Hypha**'),b=s.indexOf('To compare your processing, insert **PRE Kirin Hypha**'),c=s.indexOf('5. To measure during playback');
 assert.ok(a<b&&b<c);assert.match(s,/stop playback and recording, choose \*\*AUTO\*\* or \*\*SIGNAL → PLAN\*\*, and check that the master is silent/);
 assert.match(src('HyphaObservatoryResizeContract.h'),/\{ 300, 200, Density::compact/);
 assert.match(src('HyphaObservatoryResizeContract.h'),/\{ 900, 600, Density::inspection/);
 assert.match(src('HyphaObservatoryResizeContract.h'),/defaultSizePresetIndex = 3/);
});
