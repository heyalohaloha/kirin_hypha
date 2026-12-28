import assert from 'node:assert/strict'
import fs from 'node:fs'
import {test} from 'node:test'
const read = p => fs.readFileSync(new URL('../' + p, import.meta.url), 'utf8')
test('application display callers share an ASCII decimal writer without changing pulse units', () => {
  assert.match(read('juce_shell/src/HyphaCaptureHistoryPainter.cpp'),/fixedAscii \(seconds, 1\)\) \+ " s"/)
  assert.match(read('juce_shell/src/HyphaGuideInformationFacts.h'),/fixedAscii \(fact\.lowHz, 0\).*" Hz"/)
  assert.match(read('juce_shell/src/measure/MeasurePlanControlsLayout.h'),
    /fixedAscii \(step\.hz, 1\)[\s\S]*?fixedAscii \(step\.peakDbfs, 1\)/)
  assert.match(read('juce_shell/src/HyphaLuNeedle.h'),/fixedAscii \(std::abs \(rounded\), 1\)/)
})
test('source inventory preserves implicit owner and keeps read-only helper out of transport', () => {
  const source = read('juce_shell/src/reference_audition/ReferenceVisualBinding.cpp')
  assert.doesNotMatch(source,/display_number::fixedAscii/)
  assert.match(source,/juce::String \(calibration.pairedLoudnessDeltaDb, 9\)/)
  const prep = read('juce_shell/src/HyphaGuideInformationFacts.h')
  assert.doesNotMatch(prep,/json_text::|writeImmutable/)
})
