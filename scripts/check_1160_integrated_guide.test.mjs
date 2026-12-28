import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import test from 'node:test';
const f=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
const ja=f('docs/manual/watched_level_after_stop.ja.md');
const en=f('docs/manual/screen_and_keys.md');
const draft=f('docs/release/1.1.60-notes-draft.md');
const root=f('README.md');
const changes=f('CHANGELOG.md');
test('exact APP menu labels and do-not-rematch action in both reader languages',()=>{
 const source=f('juce_shell/src/HyphaJapaneseReference.cpp');
 assert.match(source,/Compare menu", u8"比較メニュー"/);
 assert.match(source,/Match levels", u8"音量合わせ"/);
 assert.match(ja,/比較メニュー → 音量合わせ/);
 assert.doesNotMatch(ja,/音量を合わせ直す…/);
 assert.match(draft,/Compare menu[\s\S]*Match levels/);
 assert.match(draft,/比較メニュー[\s\S]*音量合わせ/);
 assert.match(draft,/same app without opening the picker/);
 assert.match(ja,/選択画面は開かず、同じアプリ/);
});
test('Save, launch request and actual display remain separate; no fabricated measurement support',()=>{
 const i18n=f('juce_shell/src/HyphaJapaneseObservatory.cpp');
 assert.match(i18n,/Open in Kirin OS", u8"Kirin OS で開く"/);
 assert.match(i18n,/Could not verify the save.*保存を確認できませんでした/);
 assert.match(en,/Open in Kirin OS[\s\S]*does not confirm the result was displayed/);
 assert.match(ja,/Kirin OS で開く[\s\S]*MEASURE 結果を開く[\s\S]*保存を確認できませんでした/);
 assert.match(f('docs/release/1.1.60-daw-feature-evidence.md'),/earlier result does not verify current AUTO or SIGNAL/);
 assert.match(root,/\(docs\/release\/1\.1\.60-daw-feature-evidence\.md\)/);
 assert.match(changes,/Save acknowledgement is separate from reopening/);
 assert.match(en,/checked so far, not the list of hosts that can load Hypha/);
});
test('qualification and test-only large VU are not release certifications',()=>{
 const audit = f('docs/manual/u07q/watch-vu-v2-host-witness-integration.md');
 assert.match(audit,/49\s+checkpoints/);
 assert.match(audit,/do not add a verified host witness or replace v1/);
 const details = f('docs/manual/u07q/u07q-win-handoff.ja.md');
 assert.ok(details.includes('U07Q'));
 assert.doesNotMatch(draft,/U07Q|49-checkpoint|guaranteed.*(?:Hz|ms)|every DAW has passed/i);
});

test('the short support table repeats the README rows and carries no internal record names', () => {
  const rowsOf = text => text.split('\n').filter(l => /^\| (?!DAW |---)/.test(l)).map(l => l.split('|').slice(1, -1).map(t => t.trim()));
  const evidence = f('docs/release/1.1.60-daw-feature-evidence.md');
  const block = root.split('<a id="daw-support"></a>')[1].split('[Detailed records')[0];
  assert.deepEqual(rowsOf(evidence), rowsOf(block).map(r => [r[0], r[1], r[3]]));
  assert.doesNotMatch(evidence, /accept\/|HYP-|KirinValidation|\.tsv|`[0-9a-f]{9}`/);
  assert.doesNotMatch(root, /Not verified/);
});

test('README DAW table follows the stopped-start rows and separates test builds from the release build', () => {
  const rows = root.split('<a id="daw-support"></a>')[1].split('[Detailed records')[0].split('\n').filter(l => /^\| (?!DAW |---)/.test(l))
    .map(l => l.split('|').slice(1, -1).map(t => t.trim()));
  assert.equal(rows.length, 12);
  const pick = word => rows.filter(r => r[3].startsWith(word)).map(r => r[0] + ' / ' + r[1]).sort();
  assert.deepEqual(pick('Yes'), ['Ableton Live / Mac, VST3', 'Bitwig Studio / Mac, VST3', 'Cakewalk Sonar / Windows, VST3', 'Cubase / Windows, VST3',
    'Logic Pro / Mac (macOS 14.2+), AU', 'Pro Tools / Mac (macOS 14.2+), AAX', 'Pro Tools / Windows, AAX', 'REAPER / Mac, VST3', 'REAPER / Windows, VST3', 'Studio Pro / Mac, AU', 'Studio Pro / Mac, VST3', 'Studio Pro / Windows, VST3']);
  assert.deepEqual(pick('Checking'), []);
  // Setups without a row are named with the alternative.
  assert.match(root, /Cubase on Mac, the REAPER AU build, and Live and Bitwig Studio on Windows cannot start a stopped measurement/);
  // No row is left as Checking, so the legend for it is gone; what was not checked is said instead.
  for (const text of [root, f('docs/release/1.1.60-daw-feature-evidence.md')]) {
    assert.doesNotMatch(text, /Rows marked Checking|「確認中」の行|Checking \/ 確認中/);
    assert.match(text, /^Not checked on Mac: saving an Ableton Live set or a Bitwig Studio project with Hypha in it, then opening it again\.$/m);
    assert.match(text, /^Macで確かめていない事：Hyphaを挿したAbleton LiveとBitwig Studioのプロジェクトを、保存して開き直す動作です。$/m);
  }
});
