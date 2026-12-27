import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';
import test from 'node:test';
const root = fileURLToPath(new URL('..',import.meta.url));
const docRoot = path.join(root,process.env.N877_FIXED ? 'old' : '');
const d=f=>fs.readFileSync(path.join(docRoot,f),'utf8');
const s=f=>fs.readFileSync(path.join(root,f),'utf8');
const ja=d('docs/manual/measure_stopped.ja.md'), en=d('docs/manual/measure_stopped.md');
const notes=d('docs/release/1.1.60-notes-draft.md'), site=d('docs/release/1.1.60-site-copy.md');
const ch=d('CHANGELOG.md');
const privateDocs='docs/manual/u07q/';
const obs=s('juce_shell/src/HyphaJapaneseObservatory.cpp');
const source=s('juce_shell/src/measure/MeasureLayout.h');
const has=(text,...terms)=>terms.forEach(t=>assert.ok(text.includes(t),'missing '+t));
const no=(text,...terms)=>terms.forEach(t=>assert.ok(!text.includes(t),'unexpected '+t));
test('SIGNAL mirrors current labels and a start refusal is a request to read the new notice',()=>{
 const ops=s('juce_shell/src/PluginEditorOperations.cpp');
 const notice=s('juce_shell/src/HyphaObservatoryMeasure.h');
 assert.match(ops,/if\s*\(! observatoryView\.requestProductStart \(false, generation, modeRevision\)\)\s*showActionRefusal \(observatoryView\.signalStartNotice \(false, processorRef\.signalProductTransientBlock\(\)\)\);\s*return;/);
 assert.match(ops,/menu\.addItem \(signalStartAction, ready \? observatoryView\.signalMenuStartLabel\(\)\s*:\s*observatoryView\.signalStartNotice \(true, processorRef\.signalProductTransientBlock\(\)\), ready\);/);
 has(notice,'Select the measurement plan again','refusalText (false)');
 has(source,'SIGNAL request not accepted. Wait until Start is available, then press it once.');
 has(obs,'SIGNAL測定を開始','Start SIGNAL measurement','今すぐ通常の出力に戻す');
 has(ja,'MENU → SIGNAL測定を開始','測定開始','確認 −60 dBFS','通常は2回押します','音も聞こえなかった時だけ','測定計画を再選択します','再生を止めたまま');
 has(en,'MENU → Start SIGNAL measurement','Start measurement','Check −60 dBFS','Normally you press twice','you heard nothing','Select the measurement plan again','leave playback stopped');
});
test('Sonar and Pro Tools show the actual diagnostic actions without qualifying a DAW',()=>{
 const stop=s('juce_shell/src/HyphaJapaneseMeasureStops.cpp');
 has(stop,'Open Driver Settings','デバイスの設定を開く');
 has(source,'Open Driver Settings','Dynamic Plugin Processing');
 has(ja,'デバイスの設定を開く','環境設定 → オーディオ → デバイスの設定','Dynamic Plugin Processing','Dynamic Plug-In Processing');
 has(en,'Open Driver Settings','Preferences → Audio → Driver Settings','Dynamic Plugin Processing','Dynamic Plug-In Processing');
});
test('public notes and guides describe AUTO layout and keep the same bilingual topics',()=>{
 has(notes,'画面の案内。','一定の刻み','On-screen guidance.','keep an even step');
 has(ch,'一定の刻み','evenly spaced in value','デバイスの設定を開く','Open Driver Settings');
 has(ja,'一定のdBFS刻み');has(en,'constant dBFS step');
 const [j,e]=notes.split('## English');
 assert.equal((j.match(/^- \*\*/gm)||[]).length,(e.match(/^- \*\*/gm)||[]).length);
});
test('comparison opens choices before first match; rematch is still separate',()=>{
 const ui=s('juce_shell/src/HyphaReferenceAppEntry.h');
 has(ui,'more.setEnabled (active())','state.matchPercent == 100');
 has(s('juce_shell/src/HyphaReferenceAppButtonText.h'),'more.getWidth() < 46');
 has(notes,'比較メニュー','最初の音量合わせが済む前にも','Compare menu','available before the first match');
 assert.doesNotMatch(notes,/比較メニュー ▾|Compare menu ▾/);
 has(d('docs/manual/reference.md'),'before the first match','look for the down arrow','Match levels');
 has(d('docs/manual/watched_level_after_stop.ja.md'),'初回の音量合わせが終わる前でも','下向きの印','音量合わせ');
});
test('public copy points at the confirmed host/format list without creating a new entry',()=>{
 const keys='docs/manual/screen_and_keys.md';
 const table=x=>x.split('### AUTO and SIGNAL')[1].split('checked so far')[0].split('\n').filter(l=>l.startsWith('- '));
 assert.ok(table(d(keys)).length > 0);
 has(notes,'../manual/screen_and_keys.md#auto-and-signal');
 has(site,'../manual/measure_stopped.ja.md','../manual/measure_stopped.md');
 for (const f of ['docs/manual/measure_stopped.ja.md','docs/manual/measure_stopped.md'])
   assert.ok(fs.existsSync(path.join(docRoot,f)));
 no(site+notes.split('Internal review only')[0],'Logic only','LogicのAUだけ','all DAWs are supported');
});
test('Japanese BLIND wrapping and saved/project shortcuts are grounded in code',()=>{
 const wrap=s('juce_shell/src/HyphaTextStyle.cpp');
 has(wrap,'表示します','選び直します');
 has(ch,'表示します','Windowsキー','Windows-key combinations','unrecognised saved PRE disconnect');
 has(d('docs/manual/screen_and_keys.md'),'Windows+V','not handled by Hypha');
});
test('U07Q architecture handling stays in its qualification note, not in release copy',()=>{
 has(d(privateDocs+'u07q-mac-handoff.ja.md'),'試験専用Rust archiveにも同じslice','本体とbridgeの専用archiveは別','DAWの受入とはしません');
 no(site+ch+notes,'U07Q','49-checkpoint','75 ms','native-test Rust archive');
});
test('Watch v2 timing and 49 points remain an isolated observation with no shipped v2 claim',()=>{
 has(d(privateDocs+'vu-large-callback-writer-contract.ja.md'),'v33z63','v33z71','49点','ready','まだ無く');
 has(d(privateDocs+'watch-vu-v2-host-witness-integration.md'),'49\n  checkpoints','Fractional milliseconds round up','do not add a verified host witness or replace v1');
 has(s('juce_shell/src/PluginProcessorMeasurementIngress.cpp'),'16384 || windowNumFrames == 32768','independent host presentation observation is deliberately not made here');
 has(s('crates/kirin_measure/src/watch_link/fast_vu_v2_feed.rs'),'div_ceil(1_000_000)');
 no(d('docs/manual/watch.md'),'can send several timed needle');
 no(d('docs/manual/watched_level_after_stop.ja.md'),'Hyphaは時刻付きの針の位置をまとめて送れます');
});

test('both languages retain the engine-only scope and identify the two recorded test suites', () => {
 const evidence=d('docs/release/1.1.60-measurement-evidence.md');
 for(const lang of notes.split('## English')) {
   has(lang,'EBU v05','ITU-R BS.2217-2');
   no(lang,'1f89daf19','64745d0e');
 }
 has(evidence,'1f89daf19','64745d0e');
 for(const suite of ['ebu_v05_reference','itu_bs2217_reference']) {
   const name=evidence.split(suite+'::')[1]?.split('`')[0];
   assert.ok(name && s('crates/kirin_measure/tests/'+suite+'.rs').includes('fn '+name+'('),suite);
 }
 has(evidence,'ebu-v05-1f89daf19-1218.log','ebu-v05-3way-1218.md','itu-bs2217-v33z31-1219.log');
});
