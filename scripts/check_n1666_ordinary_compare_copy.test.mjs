import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';

const read = p => readFileSync(new URL('../juce_shell/src/'+p, import.meta.url), 'utf8');

test('APP uses reported transport for the pending ordinary output label, not a missing output flag',()=>{
  const paint=read('HyphaReferenceAppEntryPaint.h');
  const copy=read('app_compare/AppMatchStatusCopy.h');
  assert.match(paint,/if \(state\.awaitingAOutput \|\| state\.localDawOutputPending\)\s*title = level = tr \(app_compare::waitingForDawOutputKey \(dawPlayback\)\)/);
  assert.match(copy,/DawPlaybackView::stopped\) return "Start DAW playback\.";[\s\S]{0,170}DawPlaybackView::playing\) return "Waiting for DAW output";\s*return "Check DAW playback and output";/);
  assert.doesNotMatch(paint,/tr \(live \? "Waiting for DAW output" : "Start DAW playback\."\)/);
});
test('REFERENCE output waiting has a next step without promoting an unconfirmed route',()=>{
  const guide=read('HyphaReferenceGuide.cpp');
  assert.match(guide,/appPickerGuideLine == AppPickerGuideLine::waitForDaw\)\s*\{\s*result.heading = "Waiting for DAW output";\s*result.detail = "Check DAW playback and output";\s*\}/);
  assert.match(read('HyphaJapaneseReferenceAbcv.cpp'),/"Check DAW playback and output", u8"DAWの再生と出力を確認します"/);
});
test('answered preference counts and either-direction random imbalance are not a correct-answer rate',()=>{
  const str=read('HyphaBlindPreferenceText.h');
  const ja=read('HyphaJapaneseBlind.cpp');
  assert.match(str,/summary.total\(\) == 0\) return \{\}/);
  assert.match(str,/summary.tied\(\)\) return i18n::tr \("You chose each side %1 times\."\)/);
  assert.match(str,/in %2 of %3 answered rounds/);
  assert.match(str,/summary\.chance\.lessThanOneInHundred\(\)/);
  assert.match(str,/summary\.chance\.roundedPerHundred\(\) == 100\) return \{\}/);
  assert.match(ja,/回答した%3回のうち%2回/);
  assert.match(ja,/これ以上の差が出る確率は、1%未満です/);
  assert.doesNotMatch(str,/You answered correctly|chance that you picked/);
  for (const p of ['HyphaBlindResultSharedCapture.h','HyphaLiveBlindPreference.cpp'])
    assert.match(read(p),/blind_preference::probabilityLine/);
});
