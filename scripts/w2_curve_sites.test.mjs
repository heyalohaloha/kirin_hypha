// 測った値の線を引く所は、行き過ぎない曲線（HyphaMonotoneCurve）を通る。点と点を直線で結ばない。
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';

const src = p => readFileSync(new URL('../juce_shell/src/' + p, import.meta.url), 'utf8');
const sites = [
  'HyphaReferenceBalance.cpp', 'HyphaReferenceCueSummary.cpp', 'HyphaReferenceVersionPage.cpp',
  'HyphaReferenceRangeStrips.cpp', 'HyphaReferenceComparisonView.cpp', 'HyphaReferenceVisuals.cpp',
  'HyphaTimeHistoryObservedTrace.h', 'HyphaAbsolutePainter.cpp', 'HyphaPerceptualPainter.cpp',
  'HyphaMonoSumPainter.cpp', 'HyphaSpectrumFocusTrailPainter.cpp', 'HyphaMeasurePainter.cpp',
  'HyphaAttackBandPanes.cpp', 'HyphaAttackV2EnvelopePainter.cpp', 'HyphaAttackLoupePainter.cpp',
  'measure/SignalComparisonPainter.h', 'measure/SignalResultPainter.cpp', 'measure/AutoInventoryCard.inc',
];
test('measured value lines go through the shared monotone curve', () => {
  for (const file of sites) assert.match(src(file), /curve_runs::|monotone_curve::append/, file);
  assert.match(src('HyphaMeasureSoundPainter.h'), /curve_runs::Trace/);
  assert.match(src('measure/AutoTerrainPainter.cpp'), /const auto on = rowPoint \(y, x - dx, x, k \/ 8\.\);/);
});
test('lines with missing values are cut, not bridged', () => {
  for (const file of ['HyphaReferenceRangeStrips.cpp', 'HyphaReferenceComparisonView.cpp',
    'HyphaReferenceVisuals.cpp', 'HyphaAbsolutePainter.cpp', 'HyphaMeasurePainter.cpp',
    'HyphaMeasureSoundPainter.h', 'HyphaAttackV2EnvelopePainter.cpp',
    'measure/SignalComparisonPainter.h', 'measure/AutoInventoryCard.inc'])
    assert.match(src(file), /\.gap\(\)/, file);
});
// Strips laid side by side overlap at 125% and 150% on Windows: every seam showed as a bright line under the MONO SUM curve.
test('a change of strength is one gradient, not strips clipped side by side', () => {
  for (const file of sites) for (const [loop] of src(file).matchAll(/\bfor \([^)]*slice[^)]*\)[\s\S]{0,600}/g))
    assert.doesNotMatch(loop, /reduceClipRegion/, file);
  assert.match(src('HyphaMonoSumPainter.cpp'), /setGradientFill \(fade\.ink/);
});
