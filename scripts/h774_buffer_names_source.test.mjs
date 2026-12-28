import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
const root=process.env.H774_SOURCE || path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const load=f=>fs.readFileSync(path.join(root,f),'utf8');
const catalog=load('juce_shell/src/HyphaJapaneseMeasureStops.cpp');
const obs=load('juce_shell/src/HyphaJapaneseObservatory.cpp');
const docs=['ableton_measurement_status.ja.md','device_buffer_guide.md','host_feature_index.md','measure_stopped.ja.md','troubleshooting.md','user_guide_index.md','watched_level_after_stop.ja.md'].map(f=>load('docs/manual/'+f)).concat(load('docs/release/1.1.60-notes-draft.md'));
const labels=[
 ["Logic Pro","I/O バッファサイズ"], ["Studio Pro","デバイスバッファーサイズ"], ["Cubase","スタジオ設定"],
 ["Live","環境設定"],["Bitwig","Block size"],["Pro Tools","H/Wバッファサイズ"],["REAPER","Audio > Device"],["Sonar","デバイスの設定"]];
test('no obsolete generic buffer term in screen/readout or manuals',()=>{
 const old=/装置バッファ|装置のバッファ|デバイスバッファ(?!ーサイズ)|入出力バッファ|機器のバッファ|デバイスのバッファ/g;
 for(const text of [catalog,obs,...docs]) assert.equal((text.match(old)||[]).length,0);
 assert.ok(catalog.includes('オーディオのバッファを選択'));
 assert.ok(obs.includes('AUTO・SIGNALのオーディオのバッファ'));
});
test('8 existing host paths and source-backed field labels remain',()=>{
 for(const [host,label] of labels){
  const row=catalog.split('\n').find(l=>l.includes("Pick the same value with Choose device buffer.")&&l.includes(host));
  assert.ok(row,host); assert.ok(row.includes(label),host); assert.ok(row.includes('で値を確認'),host); assert.doesNotMatch(row,/ください/,host); // Owner1700: no request form in stop reasons
  assert.ok(row.includes('「オーディオのバッファを選択」で同じ値を選択すると開始できます。'),host);
 }
});
test('longer buffer reasons end in a real sentence; action button is separately short',()=>{
 for(const text of [catalog,obs]) {
  for(const [,key,ja] of text.matchAll(/\{ "((?:\\.|[^"\\])*)", u8"((?:\\.|[^"\\])*)"/g)){
   if(!/buffer.*(?:unverified|unconfirmed|not confirmed|not verified)/i.test(key))continue;
   assert.doesNotMatch(ja,/未確認|確認していませんです|。。/,key);
   assert.match(ja,/。$/,key);
  }
 }
 assert.match(catalog,/"Choose device buffer", u8"オーディオのバッファを選択"/);
});
test('menu manual uses exactly the same current instruction and never implies start',()=>{
 assert.ok(docs[3].includes('DAWの音声設定と同じオーディオのバッファの値を選択すると開始できます。'));
 assert.ok(docs[3].includes('オーディオのバッファを確定できませんでした。DAWの再生を停止したまま、もう一度選択できます。'));
 assert.ok(obs.includes('DAWの音声設定と同じオーディオのバッファの値を選択すると開始できます。'));
 assert.ok(docs[1].includes('測定の開始やPRE・POSTの処理の一致を確認したことにはなりません'));
});
