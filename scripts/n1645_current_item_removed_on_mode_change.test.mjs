import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
const x = readFileSync(new URL('../juce_shell/src/HyphaObservatoryMeasure.h', import.meta.url), 'utf8');
test('ordinary mode exit or rapid re-entry drops the old current item before the existing refresh', () => {
  assert.match(x, /void leaveMeasurePresentation\(\)\s*\{\s*measurement\.currentAutoItem\.clear\(\);\s*clearMeasureTransientPresentation \(true\);\s*setMeasureFilePresentation \(0\);/);
  assert.match(x, /void adoptMeasureMode \(std::uint8_t mode\)\s*\{\s*changingMeasureMode\(\);\s*measurement\.currentAutoItem\.clear\(\);[^\n]*\s*(?:measurement\.automatic = \{\};[^\n]*\s*measurement\.autoEta = \{\};\s*clearAutoBodyReturn\(\);\s*productSnapshotViewMode = 255u;\s*)?displayedMeasureMode = mode;\s*\+\+measureFileModeRevision;\s*setMeasureFilePresentation \(0\);\s*clearMeasureTransientPresentation \(true\);/);
});
