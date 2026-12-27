import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
const root=process.env.N1622_CHECKOUT??process.cwd();
const read=p=>readFileSync(resolve(root,p),'utf8');
const src=p=>read('juce_shell/src/'+p);
const state=src('app_compare/AppMatchStatusCopy.h');
const formatter=src('HyphaReferenceAppLevels.h');
const paint=src('HyphaReferenceAppEntryPaint.h');
const entry=src('HyphaReferenceAppEntry.h');
// "Matched %1 dB" lives in the notice table (after the BLIND lines it would otherwise take);
// each pair must still appear exactly once across the two tables.
const catalog=src('HyphaJapaneseReferenceAbcv.cpp')+src('HyphaJapaneseNotices.cpp');

test('fresh completion shares the exact numeric text between ordinary paint and spoken description',()=>{
   assert.match(paint,/amountText = app_levels::currentAmountText \(state, matchCopy, false, protection\)/);
   assert.match(entry,/app\.setDescription \(appDescription \+ app_levels::currentAmountDescription \(state, matchCopy,\s*returnCopy != nullptr[^;]*, protection\)\);/);
   assert.match(formatter,/const auto amount = showingReturn \? juce::String \{\} : currentAmountText \(state, copy, false, protection\);/);
   assert.match(formatter,/amount\.signedGain \? gainText \(amount\.db\) : hypha::display_number::fixedAscii \(display_decimal::rounded \(amount\.db, 1\), 1\)/);
   assert.match(state,/amountConfirmed = true/);
   assert.match(state,/! amountConfirmed \|\| pending != Pending::none \|\| generation_ != s\.generation \|\| pid_ != s\.selectedPid/);
});
test('the full label, the fitting compact label, and absent amount keep their own meaning',()=>{
   const pairs=[
     ['Level matched: %1 dB','音量を合わせました %1 dB'],
     ['Levels rematched: %1 dB','音量を合わせ直しました %1 dB'],
     ['Still %1 dB short','あと %1 dB 足りません'],
     ['Matched %1 dB','音量合わせ %1 dB'],
     ['Rematched %1 dB','音量の再調整 %1 dB'],
   ];
   for(const [en,ja] of pairs) assert.equal(catalog.split('{ "'+en+'", u8"'+ja+'" }').length,2,en);
   assert.match(paint,/if \(fitsAmount \(amountText\)\) level = amountText;/);
   assert.match(paint,/else if \(const auto compact = app_levels::currentAmountText \(state, matchCopy, true, protection\); fitsAmount \(compact\)\)/);
   // H764 から: 足りない時は present() が足りない量を出し、完了の字や成功の量で上書きしない。
   assert.match(formatter,/const bool deficit = ! handoff && initialDeficit\.isNotEmpty\(\);[\s\S]*?if \(deficit\)\s*\{\s*level = initialDeficit;/);
   assert.match(paint,/const bool ready = state\.matchPercent == 100;/);
   assert.match(paint,/else if \(ready\)[\s\S]*?level = tr \(app_compare::appMatchCompletionKey \(state, dawPlayback, matchCopy\.completedKey\(\)\)\);/);
   assert.match(paint,/if \(!deficit\) level = tr \(previousMatchHint\);/);
   assert.match(paint,/amountText\.isNotEmpty\(\) && ! handedOff && ! deficit && ! peak && ! limited/);
});
test('documentation does not claim a ceiling shortfall or a live meter as a successful full match',()=>{
 const en=read('docs/manual/reference.md'),ja=read('docs/manual/reference.ja.md');
 assert.ok(en.includes('not that a full match succeeded') && en.includes('A label marked **Last match** is not a new measurement or confirmation of the current output.'));
 assert.ok(en.includes('10 seconds of accepted input per side') && en.includes('not a release target or a live output meter'));
 assert.ok(ja.includes('「前回値」と出た場合は、今回の音量合わせや出力の確認とは別です') && ja.includes('アプリの方がまだ小さい場合'));
});
