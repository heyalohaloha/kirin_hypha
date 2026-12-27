import {readSplitSource} from './h830/read_split_source.mjs';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';
import { test } from 'node:test';
const here = path.dirname(fileURLToPath(import.meta.url)), repo = path.join(here, '..');
const [src = repo, docs = repo] = process.argv.slice(2);
const R = (root,name)=>readSplitSource(path.join(root,name),'utf8');
const S = name=>R(src,`juce_shell/src/${name}`);
const D = name=>R(docs,name);
const M = name=>D(`docs/manual/${name}.md`);
const lower = s=>s.replace(/\s+/g,' ').toLowerCase();
function includes(s, ...terms) {
  for (const term of terms) assert.ok(lower(s).includes(lower(term)), 'missing: '+term);
}
function pair(file, en, ja) {
  const text = S(file);
  const expected = [JSON.stringify(en), 'u8'+JSON.stringify(ja)];
  assert.ok(text.split('\n').some(x => expected.every(y=>x.includes(y))), 'locale pair missing: '+en);
}
const cl=D('CHANGELOG.md'), rel=D('docs/release/1.1.60-notes-draft.md'), readme=D('README.md');
test('APP label, action and rematch distinction', ()=>{
  pair('HyphaJapaneseReference.cpp','Compare menu','比較メニュー');
  pair('HyphaJapaneseReference.cpp','Match levels','音量合わせ');
  pair('HyphaJapaneseReference.cpp','End comparison (return to DAW)','比較を終了（DAWに戻る）');
  pair('HyphaJapaneseReference.cpp','Match levels','音量合わせ');
  pair('HyphaJapaneseObservatory.cpp','Choose another app','別のアプリを選択');
  includes(S('HyphaReferenceAppEntry.h'),'more.onClick = [this] { menu(); }','more.setEnabled (active())','app_compare::offersInPlaceMatch (state)');
  includes(S('HyphaCompareMenuItems.h'),'items.addItem (4, hypha::i18n::tr ("Match levels"), mayRematch)','"Choose another app"','"End comparison (return to DAW)"');
  includes(M('reference'),'comparison is active','before the first match','not the initial app picker','Opening the menu alone does not start it.');
  includes(M('watched_level_after_stop.ja'),'比較が有効な状態','最初のアプリ選択とは別','比較メニューを開くだけでは、音量は変わりません');
  includes(cl,'Compare menu ▾','比較メニュー ▾','Match levels','音量合わせ');
  includes(rel,'Compare menu','比較メニュー','Match levels','音量合わせ');
  assert.doesNotMatch(rel,/Compare menu ▾|比較メニュー ▾/);
});
test('AUTO Sonar guidance is not a host settings command or completed measurements', ()=>{
  pair('HyphaJapaneseMeasureStops.cpp','Open Driver Settings','デバイスの設定を開く');
  pair('HyphaJapaneseMeasureStops.cpp','Check Audio Engine and FX','Audio EngineとFXを確認');
  pair('HyphaJapaneseMeasureStops.cpp','I/O buffer unverified.\nOpen Driver Settings.','オーディオのバッファは確認していません。\nデバイスの設定を開くと確認できます。');
  includes(S('measure/MeasureLayout.h'),'if (code == "BLOCKED SONAR DEVICE BUFFER") return "Open Driver Settings";','return "Check Audio Engine and FX"');
  includes(M('measure_stopped'),'the short I/O buffer notice in both AUTO and SIGNAL','Hypha does not open or change those settings for you','Seeing stopped processing arrive does not confirm the buffer');
  includes(M('measure_stopped.ja'),'AUTOとSIGNALの短いバッファ案内','Hyphaから設定を開いたり変更したりはしません','停止中の処理が届くことと、バッファが確認できることは別です');
});
test('AUTO long guidance has conditional placement; preparation is not permission to start', ()=>{
  const en='Preparing stopped measurement. Keep playback stopped and wait for Start to become available.';
  const ja='停止中の測定を準備中\n再生は停止したまま、開始が有効になるまで待機';
  pair('HyphaJapaneseObservatory.cpp',en,ja);
  const painter=S('HyphaMeasurePainter.cpp');
  includes(painter,'plan.inRow = true','plan.band = 0; plan.inMain = true','else if (plan.band > 0)','if (plan.inMain)');
  includes(M('measure_stopped'),en,'can appear below the controls or in the plot area');
  includes(M('measure_stopped.ja'),'停止中の測定を準備中','再生は停止したまま開始が有効','グラフの場所に案内');
  for(const doc of [cl,rel]){
    includes(doc,'plot area','グラフの場所');
    assert.doesNotMatch(doc,/dedicated (band|row)|gets its own row|gives longer guidance its own row|専用の帯に表示/);
  }
});
test('SIGNAL heading, picker, actual start and interruptions are different states', ()=>{
  includes(S('measure/SignalPlanPainter.cpp'),'u8"試験音の計画"','"Test signal plan"');
  pair('HyphaJapaneseObservatory.cpp','PLAN','計画');
  pair('HyphaJapaneseObservatory.cpp','Start SIGNAL measurement','SIGNAL測定を開始');
  pair('HyphaJapaneseObservatory.cpp','Select the measurement plan again','測定計画を再選択します');
  includes(S('measure/MeasureActions.h'),'changePlan { "PLAN", false }','changePlan.onClick = [this] { choosePlanValue (0); }');
  includes(S('measure/MeasurePlanControlsLayout.h'),'Selecting a plan does not start it.');
  includes(S('HyphaObservatoryMeasure.h'),'return repeatPlan.isVisible()','i18n::tr ("Start SIGNAL measurement")');
  includes(S('measure/SignalPlanPainter.cpp'),'snapshot.takeInterrupted && snapshot.results.empty()','i18n::tr ("Measurement interrupted. Check PRE and POST before measuring again.")');
  includes(S('HyphaJapaneseMeasureStops.cpp'),'PREとPOSTを確認してから再測定します。');
  includes(M('measure_stopped'),'**PLAN** under **Test signal plan**','Choosing the plan does not start','not one that is still waiting to start');
  includes(M('measure_stopped.ja'),'**試験音の計画** の **計画**','計画を選ぶだけでは測定は始まりません','開始を待つ表示とは別');
  includes(M('screen_and_keys'),'**PLAN** under **Test signal plan**','does not start a measurement');
});
test('SOUND and AUTO save acknowledgement versus reopening or a partial CSV', ()=>{
  pair('HyphaJapaneseObservatory.cpp','Open in Kirin OS','Kirin OS で開く');
  pair('HyphaJapaneseObservatory.cpp','Requesting Kirin OS','Kirin OS に開くよう依頼中');
  pair('HyphaJapaneseObservatory.cpp','JSON saved. CSV could not be saved.','JSONは保存しました。CSVは保存できませんでした。');
  pair('HyphaJapaneseObservatory.cpp','The saved result is no longer here.','保存した結果が元の場所にありません。');
  pair('HyphaJapaneseObservatory.cpp','If you moved the file, choose it from Lens → Hypha. Otherwise, save the result again.','移動したファイルは Lens → Hypha から再選択できます。見つからなければ結果をもう一度保存できます。');
  includes(M('screen_and_keys'),'not confirm the result was displayed','The saved result is no longer here.','select a moved file','JSON saved. CSV could not be saved.');
  includes(M('watched_level_after_stop.ja'),'依頼しただけでは中身の表示は未確認','保存した結果が元の場所にありません。','移動先の .hyphameasure','JSONは保存しました。CSVは保存できませんでした。');
});
test('BLIND 5/10 needs an answer and both current sides; cues and export do not disclose unanswered sources', ()=>{
  const en='Answer once and hear both current sides to reveal', ja='1回以上回答し、今の両方を聴くと結果を表示できます';
  pair('HyphaJapaneseBlind.cpp',en,ja);
  pair('HyphaJapaneseBlind.cpp','All rounds answered; reveal when ready','すべて選択しました。準備ができたら結果を表示します');
  pair('HyphaJapaneseBlind.cpp','Only answered rounds count. The unanswered sources stay anonymous.','集計は回答済みの回だけです。未回答の回の音源名は表示しません。');
  includes(S('HyphaLiveBlindPreference.cpp'),'screen.revealEnabled = memory->preference.canReveal() && current.trial.hasCurrentRevealCredit()','if (screen.revealEnabled && !screen.guidanceShown)','if (singleListen) return','suppressUnavailableAction','if (deck == "Reveal the sources when ready") deck.clear()');
  includes(S('live_compare/LiveBlindSession.h'),'played == 3 && creditCoherent && !needsRelisten','cmd.epoch() != expectedEpoch || preferenceAnswers == 0 || !round.hasCurrentRevealCredit()');
  includes(M('blind'),ja,'hear both sources in the current round','only answered rounds count','stay hidden in the result and saved image','if that no longer counts, listen to both sources again');
  includes(M('ab_compare'),'hear both sources in the current round','only the answered choices');
  for(const doc of [cl,rel,readme]) includes(doc,'in the current round');
  for(const doc of [cl,rel]) includes(doc,'1回以上回答し、今の回の両方を聴');
  assert.doesNotMatch(M('blind'),/After at least one answer, you can press/);
});
test('Do not alter the previously documented host matrix or add a release claim', ()=>{
  const rows=M('screen_and_keys');
  includes(rows, '- Logic Pro / AU, macOS 14.2 or later');
  for (const host of ['Cubase', 'Sonar']) {
    const row=rows.split('\n').find(line => line.startsWith('| '+host+' / Windows VST3 |'));
    assert.ok(row); includes(row, 'Start offered', 'In the support table', 'AUTO・SIGNALとも対象');
    assert.doesNotMatch(row, /AUTOとは別|SIGNALの記録のみ/);
  }
  includes(rel,'A host name or a setting is not a result on this version.','DAW名の表示、設定、この版での実機検証は別');
  assert.doesNotMatch(rel,/all (DAWs|hosts) (are qualified|passed)|全DAWで確認済み/i);
});

test('release copy states permanent removal; current manuals explain earlier files, not how to start one', () => {
  for (const doc of [cl, rel]) includes(doc, 'Keep, All Keep and the Record workflow they started have been permanently removed',
    'Keep、All Keep、およびそこから始めるRecordを廃止しました', 'Previously saved record files are not deleted',
    '保存済みの記録ファイルは削除されません');
  for (const doc of [readme,M('record'),M('design'),M('what_it_measures'),M('ab_compare'),M('observation_domains')])
    assert.doesNotMatch(doc,/All Keep|temporarily disables new sessions|new Keep sessions/i);
  includes(M('record'), 'Updating Hypha does not delete previously saved Record files', 'does not show these old records in Drop Result');
  includes(M('watch'), 'does not edit earlier recording files');
  assert.doesNotMatch(M('watch'), /Capture, Record and calibration unchanged/i);
  includes(rel, 'Comparing plots does not export a result file', '結果ファイルの保存とは別の操作です');
  includes(D('docs/release/1.1.60-site-copy.md'), 'select it in Lens in a compatible Kirin OS installation',
    '対応するKirin OSのLensで選んで開きます');
});

import {readFileSync} from "node:fs";


test("LISTEN preference is not playback or BLIND credit and MATCH follow is bounded", () => {
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorState.cpp",import.meta.url),"utf8"); for (const s of ["\"live_listen_pre\"", "remembered only; never starts LISTEN", "liveCompare.authority.restoringState()"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/live_compare/LiveCompareMatch.h",import.meta.url),"utf8"); for (const s of ["followReachDb = 6.0"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/HyphaLiveBlindPreference.cpp",import.meta.url),"utf8"); for (const s of ["screen.revealEnabled = memory->preference.canReveal() && current.trial.hasCurrentRevealCredit()"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/live_compare/LiveBlindSession.h",import.meta.url),"utf8"); for (const s of ["played == 3 && creditCoherent && !needsRelisten"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../AGENTS.md",import.meta.url),"utf8"); for (const s of ["BLINDの代替POSTをPREの聴取済みに数えず", "追従はBlindへ持ち込まない", "END、保存stateの復元、pair／format／ownerの変更は旧権限を終える"]) assert.ok(x.includes(s), s); }
});


test("Hybrid VU menu says the DAW is recording while keeping its saved compatibility key", () => {
    { const x=readFileSync(new URL("../juce_shell/src/PluginEditorOperations.cpp",import.meta.url),"utf8"); for (const s of ["Hybrid VU during DAW recording", "processorRef.hybridVuOnRecordPreference()"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/HyphaJapaneseMenus.cpp",import.meta.url),"utf8"); for (const s of ["DAWの録音中はHybrid VUを表示"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorState.cpp",import.meta.url),"utf8"); for (const s of ["\"hybrid_vu_on_record\"", "restoredHybridVuOnRecord"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/HyphaObservatoryView.h",import.meta.url),"utf8"); for (const s of ["return ! measurementOnlySurround", "return hostRecording && hybridVuOnRecordEnabled"]) assert.ok(x.includes(s), s); }
    assert.doesNotMatch(readFileSync(new URL("../juce_shell/src/PluginEditorOperations.cpp",import.meta.url),"utf8"), /"Show Hybrid VU while recording"/);
});
