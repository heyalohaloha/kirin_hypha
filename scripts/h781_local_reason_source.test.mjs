import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';
const f=n=>fs.readFileSync('juce_shell/src/'+n,'utf8');
test('CUE local reason follows actual comparability and match prerequisite, both layouts',()=>{
 const s=f('HyphaReferenceCueSummary.cpp');
 assert.match(s,/const auto localReason = ! cueComparisonWindowReady \(state\)/);
 assert.match(s,/A and C not comparable\. Choose another C song[\s\S]*A and C not comparable yet\. Keep playing A/);
 assert.match(s,/! std::isfinite \(gain\) \? juce::String \("LEVEL NOT MATCHED"\)/);
 assert.match(s,/if \(! std::isfinite \(value\)\) help::note \(cell, localReason\)/);
 assert.match(s,/help::note \(cell, localReason\);\s*g.setColour \(COL_MUTED\)/);
});
test('V local reason follows sameSectionReady or level match, not a guessed per-band fact',()=>{
 const s=f('HyphaReferenceVersionPage.cpp');
 assert.match(s,/const auto bandUnavailableReason = ! ready/);
 assert.match(s,/A and V measurement windows are not comparable/);
 assert.match(s,/! std::isfinite \(gainDb\) \? juce::String \("LEVEL NOT MATCHED"\)/);
 assert.match(s,/help::note \(cell, bandUnavailableReason\);\s*g.setColour \(COL_MUTED\)/);
});
test('Range A missing observation uses actual A readiness only; no other channel reason synthesized',()=>{
 const s=f('HyphaReferenceRangeStrips.cpp');
 assert.match(s,/! bar.shown && letter == "A" && ! sides.aReady/);
 assert.match(s,/help::note \(number, "Play another A passage"\)/);
 assert.match(s,/! item.aBar.shown && ! sides.aReady[\s\S]*help::note \(aArea, "Play another A passage"\)/);
 assert.match(s,/item.otherText = item.otherBar.shown \? valueText/);
});
test('New window prerequisite labels have bilingual exact keys',()=>{
 const s=f('HyphaJapaneseReferenceAbcv.cpp');
 assert.match(s,/A and C not comparable yet\. Keep playing A[\s\S]*AとCはまだ比較不可。Aの再生を継続[\s\S]*A and C not comparable\. Choose another C song[\s\S]*AとCは比較不可。別のCの曲を選択/);
 assert.match(s,/A and V measurement windows are not comparable[\s\S]*AとVの測定区間を比較できません/);
});
