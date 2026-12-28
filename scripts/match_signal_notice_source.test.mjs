import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {test} from 'node:test'
import {join} from 'node:path'
const base=process.env.HYPHA_SOURCE_CONTRACT_ROOT||process.cwd()
const c=(p)=>readFileSync(join(base,'juce_shell/src',p),'utf8')
test('v46 old red: named terminal signal failure can use the observed per-side silence, not just a total failure',()=>{
 assert.match(c('PluginEditorLiveCompare.cpp'),/NamedMatchToastScope signalScope \{\s*pendingPlan\.signalHintGeneration, openingRun, pendingPlan\.signalHint \}/)
 assert.match(c('PluginEditorFeedback.cpp'),/namedSignalNotice \(namedMatchToastScope\.hint\)/)
 assert.match(c('HyphaJapaneseNotices.cpp'),/No sound reached PRE\.\\nCheck mute, solo and monitoring/)
})
test('elapsed window and original success or gain logic are not reclassified by the display hint',()=>{
 const m=c('live_compare/LiveCompareMatch.cpp')
 assert.match(m,/if \(frames < static_cast<std::int64_t> \(minimumSeconds \* sampleRate\)\)/)
 assert.match(m,/if \(! analyse \(post, pre, frames, sampleRate, result\)\)[\s\S]*?historyStillValid[\s\S]*?finiteSignalHint[\s\S]*?historyStillValid[\s\S]*?result\.failure = MatchFailure::notEnoughSignal/)
 assert.match(m,/plan\.failure = result\.failure;\s*if \(! result\.ok\(\)\) return plan;/)
})
test('only current named playback may attribute a quiet side; unrelated or old observations keep generic copy',()=>{
 const s=c('PluginProcessorLiveMatchRequest.cpp')
 assert.match(s,/measured\.generationBound\s*&& ! candidateCompareActive\(\) && activelyProcessingPlayback\(\)/)
 assert.match(s,/plan\.signalHintGeneration != state\.sessionGeneration\s*\|\| candidateCompareActive\(\) \|\| ! activelyProcessingPlayback\(\)/)
 assert.match(s,/plan\.signalHint = hypha::live_compare::SignalHint::unknown/)
})

test('localized narrow notices reserve the existing two-line path and keep the input check neutral when the side is unknown',()=>{
 const words=c('HyphaJapaneseNotices.cpp')
 const footer=c('HyphaFooterNoticeFont.h')
 const matched=words.split('\n').filter(x=>x.includes('No sound reached') || x.includes('No MATCH: insufficient signal') || x.includes('No MATCH: the window changed'))
 assert.equal(matched.length,5)
 assert.ok(matched.every(x=>x.split('\\n').length===3))
 assert.ok(footer.includes("text.containsChar ('\\n')"))
 assert.ok(words.includes('Signal too weak. Check input levels'))
})
