import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const src=p=>readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
test('live TIME with unavailable shown M/S/TP has reason without inventing a cause',()=>{
 const s=src('HyphaTimeSnapshotPainter.cpp');
 assert.match(s,/mainReadingReason \(const Component& component, bool showMomentary\)[\s\S]*currentReason \(component\)[\s\S]*showMomentary && ! component\.currentAvailable \(Metric::momentary\)[\s\S]*! component\.currentAvailable \(Metric::shortTerm\)[\s\S]*! component\.currentAvailable \(Metric::truePeak\)[\s\S]*noShortTerm && ! noPeak\) return "LUFS-S shows after 3 s of play"[\s\S]*"Reading unavailable"/);
 assert.match(s,/const auto mainReason = firstPlay \? juce::String\(\) : mainReadingReason \(main, showMomentary\);[\s\S]*drawText \(g, mainReason, layout\.mainStatus/);
 assert.match(src('HyphaJapaneseTimeSnapshot.cpp'),/\{ "Reading unavailable", u8"測定値は確認できません" \}/);
});
// まだ一度も測っていない時（firstPlay）は、中央の案内 1 か所だけにする（B の決め 2026-12-24）。
test('compact shared status prioritizes missing main, while PSR help independently explains its own missing metric',()=>{
 const s=src('HyphaTimeSnapshotPainter.cpp');
 assert.match(s,/const auto status = mainReason\.isNotEmpty\(\) && layout\.mainStatus\.isEmpty\(\)[\s\S]*targetText \(main\.facts\.current\.target\) \+ ": " \+ text_style::shownText \(mainReason\)[\s\S]*reason\.isNotEmpty\(\)/);
 assert.match(s,/currentReason \(presentation\.psr\(\)\)[\s\S]*! presentation\.psr\(\)\.currentAvailable \(Metric::psr\)[\s\S]*PSR unavailable for this reading/);
});
