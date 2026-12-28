import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read = p => readFileSync(new URL('../' + p, import.meta.url), 'utf8');
const en = read('docs/manual/reference.md');
const ja = read('docs/manual/reference.ja.md');
const ui = read('juce_shell/src/HyphaReferenceAppEntry.h');
const copy = read('juce_shell/src/HyphaJapaneseReference.cpp');
const paint = read('juce_shell/src/HyphaReferenceAppEntryPaint.h');
const menu = read('juce_shell/src/HyphaCompareMenuItems.h');

test('empty app listing is neither a Windows-only instruction nor loading failure', () => {
  const key = 'No eligible app was listed. Open an app on this computer and press APP again.';
  assert.ok(ui.includes('case Reason::noEligibleAppListed: return hypha::i18n::tr ("' + key + '")'));
  assert.ok(copy.includes('{ "' + key + '", u8"選択できるアプリが表示されませんでした。この端末でアプリを開き、APPを押します。" }'));
  assert.match(ui, /case Reason::appListFailed:[^\n]*Could not finish loading the app list/);
  assert.match(paint, /Reason::noEligibleAppListed \? "Open an app here, then press APP."/);
});

test('same app rematch, replacement and END stay distinct across the docs', () => {
  for (const [d, rematch, replace, end] of [
    [en, 'Match levels', 'Choose another app', 'End comparison (return to DAW)'],
    [ja, '音量合わせ', '別のアプリを選択', '比較を終了（DAWに戻る）'],
  ]) for (const key of [rematch, replace, end]) assert.ok(d.includes(key), key);
  assert.match(menu, /"Match levels"\), mayRematch/);
  assert.match(menu, /"Choose another app"\), mayChoose/);
  assert.match(menu, /"End comparison \(return to DAW\)"\)/);
  assert.match(en, /DAW switches the audible side; End closes the comparison/);
  assert.match(ja, /DAWボタンは聴く音の切替、明示終了は比較を閉じる操作/);
});

test('both app help pages separate Mac/Windows and list ten FAQs with four familiar sources', () => {
  for (const [d, peer] of [[en, 'macOS 14.2 or later'], [ja, 'macOS 14.2以降']]) {
    const platforms = d.split('<a id="app-platforms"></a>')[1];
    const faq = d.split('<a id="app-faq"></a>')[1]?.match(/^\n#{2,3} [^\n]+\n\n((?:[^\n]+\n){10})/)[1];
    assert.ok(platforms?.includes(peer));
    assert.ok(platforms?.includes('Windows 11'));
    assert.deepEqual([...faq.matchAll(/^(\d+)\. \*\*/gm)].map(m => Number(m[1])), [1,2,3,4,5,6,7,8,9,10]);
    for (const app of ['Spotify','Apple Music','Amazon Music','YouTube']) assert.ok(faq.includes(app));
  }
  assert.match(ja, /保護されている音声は比較できません/);
  assert.match(en, /Protected audio is not compared/);
});

test('match, current output, output return and platform limit are different', () => {
  assert.match(en, /100%[\s\S]{0,170}Matching and confirmed output are separate/);
  assert.match(ja, /100%[\s\S]{0,150}音量合わせの完了と、実際の出力は別/);
  assert.match(en, /Waiting for DAW output[\s\S]{0,135}does not prove return/);
  assert.match(ja, /DAW の出力を確認中[\s\S]{0,120}復帰を確認した印ではありません/);
  assert.match(en, /−1 dBTP/);
  assert.match(ja, /−1 dBTP/);
  assert.match(paint, /if \(heard\)[\s\S]{0,130}"Listening to %1"/);
  assert.match(paint, /else if \(ready\)[\s\S]{0,220}"Checking %1 output"/);
});
