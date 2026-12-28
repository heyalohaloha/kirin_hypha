import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
const read = path => readFileSync(new URL('../juce_shell/src/' + path, import.meta.url), 'utf8').replace(/\r\n/g, '\n');
const entry = read('HyphaReferenceAppEntry.h');
const paint = read('HyphaReferenceAppEntryPaint.h');
const visibleRows = (height, width, hasDetail = false, matching = false) => {
  const large = width >= 720, wide = width >= 520;
  const headRoom = hasDetail && matching ? 30 : 24;
  const rowH = Math.max(18, Math.min(large ? 50 : wide ? 34 : 24, Math.trunc((height - headRoom) / 4)));
  return height >= 4 * rowH + 16 ? 'four rows' : 'headline only';
};

test('a language refresh re-translates ordinary displayed keys; no previous-language completed value is cached', () => {
  assert.match(entry, /displayLanguage == language && idle \(state\) && idle \(snapshot\)/);
  assert.match(entry, /const bool languageChanged = displayLanguage != language;\s*displayLanguage = language;\s*if \(languageChanged\) resized\(\);/);
  assert.match(entry, /appDescription \+= " " \+ i18n::tr \(matchCopy\.completedKey\(\)\)/);
  assert.match(paint, /level = tr \(app_compare::appMatchCompletionKey \(state, dawPlayback, matchCopy\.completedKey\(\)\)\);/);
  assert.match(entry, /void retireWaitPresentation\(\) noexcept\s*\{\s*hasDisplayed = audioSharingHint = false;\s*matchCopy = \{\};/);
});

test('short original panel has a headline fallback, with usual missing-signal guidance and no obsolete completion label', () => {
  assert.match(paint, /const int headRoom = detail\.isNotEmpty\(\) && matching\(\) \? 30 : 24;/);
  assert.match(paint, /const auto rowH = juce::jlimit \(18, large \? 50 : wide \? 34 : 24, \(area\.getHeight\(\) - headRoom\) \/ 4\);/);
  assert.match(paint, /if \(area\.getHeight\(\) < 4 \* rowH \+ 16\)\s*return message \(protection\.nextKey \? tr \(protection\.nextKey\)\s*:\s*deficit \|\| peak \|\| handedOff \|\| showsAmount \|\| previousMatchHint != nullptr \? level\s*:\s*audioSharingHint \? tr \("Check audio device sharing"\) : title\);/);
  assert.match(paint, /matchingWaitKey \(ask, dawMatchGuidanceKey\(\)\)\)\s*title = named \(wait, true\);/);
  assert.ok(!paint.includes('tr ("Initial match")'));
  for (const width of [300, 375, 900]) {
    assert.equal(visibleRows(72, width), 'headline only', 'short content ' + width);
    assert.equal(visibleRows(88, width), 'four rows', 'minimum content boundary ' + width);
    assert.equal(visibleRows(160, width, true, true), 'four rows', 'taller matching content ' + width);
  }
});

test('ordinary ending, idle and new-ready headings come before any completed label', () => {
  const result = paint.indexOf('matchCopy.completedKey()');
  assert.ok(result > 0);
  for (const key of ['if (state.phase == Phase::idle)', 'returnPhaseDisplayKey (state)', '"App selected. Press the app button to start comparing."']) {
    const pos = paint.indexOf(key);
    assert.ok(pos >= 0 && pos < result, key);
  }
});


test('manual action names match actual menu keys and Japanese catalog, while statuses remain statuses', () => {
  const manual = file => readFileSync(new URL('../docs/manual/' + file, import.meta.url), 'utf8').replace(/\r\n/g, '\n');
  const keys = read('HyphaCompareMenuItems.h');
  const dictionaries = read('HyphaJapaneseReference.cpp') + read('HyphaJapaneseObservatory.cpp');
  const pairs = [['Match levels','音量合わせ'], ['Choose another app','別のアプリを選択'],
                 ['End comparison (return to DAW)','比較を終了（DAWに戻る）']];
  for (const [en, ja] of pairs) {
    assert.ok(keys.includes(`i18n::tr ("${en}")`), en);
    assert.ok(dictionaries.includes(`{ "${en}", u8"${ja}" }`), ja);
    assert.ok(manual('reference.md').includes(en));
    assert.ok(manual('reference.ja.md').includes(ja));
  }
  const stopGuide = manual('watched_level_after_stop.ja.md');
  assert.ok(stopGuide.includes('**比較メニュー → 比較を終了（DAWに戻る）**'));
  assert.ok(!stopGuide.includes('比較を終了（DAW に戻る）'));
  assert.ok(manual('reference.md').includes('status message **Match levels again** (not an extra button)'));
  assert.ok(!keys.includes('"Match levels again"'));
  assert.ok(read('app_compare/DirectAppVolumeDisplay.h').includes('"Match levels again"'));
  assert.ok(read('HyphaJapaneseMenus.cpp').includes('{ "PRE connection", u8"PREとの接続" }'));
  assert.ok(manual('pairing.ja.md').includes('**PREとの接続**'));
  assert.ok(read('HyphaJapaneseBlind.cpp').includes('{ "SAVE IMAGE", u8"画像を保存" }'));
  assert.match(read('HyphaBlindScreen.h'), /saveImage \{ "SAVE IMAGE", true, text_style::LabelPolicy::fixed \}/);
  assert.ok(manual('blind.ja.md').includes('**SAVE IMAGE**（画像を保存）'));
});

test('the hand-restore sentence is laid out above the choose button, not across it', () => {
  assert.match(paint, /area = area\.withHeight \(app_rail::pickerPromptHeight \(area\.getHeight\(\), int \(heading\)\)\);\s*if \(state\.volumeNeedsHand\) return message/);
});
