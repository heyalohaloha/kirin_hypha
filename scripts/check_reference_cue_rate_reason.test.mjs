import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';
const read=f=>readFileSync(new URL('../juce_shell/src/'+f,import.meta.url),'utf8');
test('only a verified source can diagnose a Cue rate disagreement; no fallback playback grant',()=>{
 const ranges=read('reference_audition/ReferenceCueMatch.cpp');
 assert.match(ranges,/if \(! verified\) return levels;\s*if \(cue\.sampleRateHz != verified->sampleRateHz\)\s*\{\s*levels\.cueRateMismatch = true;\s*return levels;/);
 assert.match(read('reference_audition/ReferenceRuntimeV2Workspace.cpp'),/next\.cueRateMismatch = levels\.cueRateMismatch/);
 assert.match(read('PluginEditorReferenceRoles.cpp'),/if \(! state\.cueKirin && checkRole\.cueRateMismatch\)/);
 assert.match(read('HyphaReferenceStages.cpp'),/case CueSubstitute::cueRateMismatch: return "Cue and analysis sample rates differ/);
});

test('real B source revalidation shows checking, still waits, and never grants output', () => {
 const body=read('reference_audition/ReferenceComparisonPending.cpp');
 const branch=body.split('if (revalidating || state.auditionPages == AuditionPageState::sourceUnavailable)')[1]?.split('if (state.auditionPages')[0];
 assert.ok(branch);
 assert.match(branch,/publish \(Stage::checking, callbackLive, "reference_source_revalidating"\);\s*return;/);
 assert.doesNotMatch(branch,/dropResume|startB|startFailed|sourceChanged|selectA/);
 assert.match(read('HyphaReferencePendingUI.h'), /reasonCode == "reference_source_revalidating"\)\s*return "VERIFYING SOURCE"/);
 assert.match(read('HyphaReferenceRoles.cpp'), /verifyingSource = selected && ! playing && waiting\s+&& current.pendingAudition.reasonCode == "reference_source_revalidating"/);
 assert.match(read('HyphaReferenceSongList.cpp'), /missing \? row.preparation : row.playing \? "PLAYING" : row.verifyingSource \? "CHECKING" : row.switching \? "SWITCHING"/);
 assert.match(read('HyphaJapaneseReference.cpp'), /"VERIFYING SOURCE", u8"/);
 assert.match(body, /AuditionPageState::readFailed[\s\S]+?"reference_audio_read_failed"/);
});


test("C detail display, C Cue and B numeric targets are separate", () => {
    { const x=readFileSync(new URL("../juce_shell/src/HyphaReferenceCheckPage.cpp",import.meta.url),"utf8"); for (const s of ["Show or hide details without changing the sound or comparison.", "else detailsOpen = ! detailsOpen;", "onSetCheckSong (song)"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/HyphaReferenceCheckNow.cpp",import.meta.url),"utf8"); for (const s of ["state.comparisonSlot != 2", "if (state.followA)"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/reference_audition/ReferenceComparisonController.cpp",import.meta.url),"utf8"); for (const s of ["targets.restore (value.targets);", "reference.selectA(); // A target has no audio", "selectVisualSlot (3);"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/HyphaReferenceOverlay.h",import.meta.url),"utf8"); for (const s of ["Targets have no audio. Choose a song"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../docs/manual/reference.md",import.meta.url),"utf8"); for (const s of ["Targets saved by an earlier version while C was selected remain available in B"]) assert.ok(x.includes(s), s); }
});


test("Reference B selection, audible match and return-to-A are observably separate", () => {
    { const x=readFileSync(new URL("../juce_shell/src/reference_audition/ReferenceComparisonController.cpp",import.meta.url),"utf8"); for (const s of ["selectA();", "normalOutputSlot", "restoreSettings"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/reference_audition/ReferenceComparisonSettings.h",import.meta.url),"utf8"); for (const s of ["A saved B choice is a control preference, never a prepared source or permission."]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessor.cpp",import.meta.url),"utf8"); for (const s of ["excluded.bypassed = true", "if (isNonRealtime()) referenceAuditionController->noteOfflineRender()"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/HyphaReferenceOverlay.h",import.meta.url),"utf8"); for (const s of ["Targets have no audio. Choose a song"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../docs/manual/reference.md",import.meta.url),"utf8"); for (const s of ["fade back to A", "the ceiling", "remain available in B's list"]) assert.ok(x.includes(s), s); }
});
