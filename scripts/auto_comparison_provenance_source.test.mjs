import assert from 'node:assert/strict'
import fs from 'node:fs'
import {test} from 'node:test'
const source = x => fs.readFileSync(new URL('../juce_shell/src/' + x, import.meta.url), 'utf8')
test('ordinary product editor only captures accepted live AUTO snapshots for comparison', () => {
 const editor = source('measure/AutoComparisonEditor.h')
 assert.match(editor,/captureObservedForComparison \(\*presented, pair\)/)
 assert.match(editor,/compareReadOnly \(\*autoComparisonA, current\)/)
 assert.doesNotMatch(editor,/launchSavedFile|chooseMeasureResultFile|takeResult\(|resumed_runs|std::ifstream/)
 const adapter = source('measure/AutoRunComparisonAdapter.h')
 assert.match(adapter,/Source::ordinaryObserved, sameEditorPair, logical, false, false/)
 assert.doesNotMatch(adapter,/Source::previousExplicitRead|launchSavedFile|readResultFile/)
})
test('overlap demotes an observation without rewriting a prior result', () => {
 const gate = source('measure/AutoRunComparisonProvenance.h')
 assert.match(gate,/otherProofs.count \(p.take\)\) p.value.reset\(\)/)
 assert.match(gate,/auto filtered = original/)
 assert.match(gate,/! episodesKnown \(x\) \|\| ! episodesKnown \(y\)/)
})
