import assert from 'node:assert/strict';
import test from 'node:test';
import {readFileSync} from 'node:fs';
const src = p => readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
const layout=src('measure/MeasureLayout.h');
const body=(fn)=>layout.split('static juce::String '+fn+' (')[1].split('static juce::String')[0];
const cases=[];
for (const [panel,code,en,ja] of cases) {
    test(panel+' gives a scoped action for '+code,()=>{
        assert.ok(body(panel).includes('if (code == '+JSON.stringify(code)+')\n            return '+JSON.stringify(en)+';'));
        assert.ok(translations.includes('{ '+JSON.stringify(en)+', u8'+JSON.stringify(ja)+' }'));
        assert.ok(ja.split('\n').length<=(panel==='compactBlockText'?2:1));
        assert.ok(en.split('\n').length<=(panel==='compactBlockText'?2:1));
    });
}

test('Logic no-stopped-audio path is still AU-specific and not a SOUND fallback',()=>{
    const control=src('signal/ProductController.cpp');
    assert.match(control,/wrapperType == wrapperType_AudioUnit && why == PassiveObservation::ReadState::noRecentCallback\s*&& stoppedNoticeLogic/);
    assert.match(body('blockText'),/BLOCKED AU LOGIC STOPPED CALLBACK"\)\s*return "No stopped audio from Logic\. Select the empty software instrument track \(not Stereo Out\), with PRE then POST enabled\. Leave playback stopped; wait for Start\.";/);
    assert.match(body('blockText'),/BLOCKED LOGIC PRE CHECK NOT QUIET[^\n]*\n[^\n]*stop MIDI or other input/);
});
test('the added raw VST3 timing is not wired into AU',()=>{
    const clocks=src('PluginProcessorHostClock.cpp');
    assert.match(clocks,/if \(wrapperType == juce::AudioProcessor::wrapperType_VST3\)\s*\{\s*vst3BlockTiming\.processMode/);
    assert.match(clocks,/wrapperType == juce::AudioProcessor::wrapperType_AudioUnit\s*&& hypha::clock_source_contract::audioUnitV2UsesRenderTimeline/);
    const buffer=src('signal/HostBuffer.cpp');
    assert.match(buffer,/h.wrapper == 1 && \(name == "Logic Pro" \|\| name == "Logic Pro X"\)/);
    assert.match(buffer,/if \(separateLogicAu\) return \{\}/);
});
test('chooser entry and AUDIO receipt are different from file reopen',()=>{
    const editor=src('PluginEditorReference.cpp');
    assert.match(editor,/referenceAppEntry.request = requestApp/);
    assert.match(src('HyphaReferenceAppEntry.h'),/reference-app-options/);
    assert.match(src('HyphaMeasureOpen.h'),/hyphameasure/i);
});


test("fixed v236: LOGIC-AU normal routing evidence remains distinct", () => {
    { const x=readFileSync(new URL("../juce_shell/src/signal/ProductBlockMessage.h",import.meta.url),"utf8"); for (const s of ["name == \"Logic Pro\" || name == \"Logic Pro X\"", "auHelperName (executable) && logicAuReportVersion (report) != 0"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorState.cpp",import.meta.url),"utf8"); for (const s of ["liveCompare.authority.restoringState()", "measure_view_mode"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/signal/ProductController.cpp",import.meta.url),"utf8"); for (const s of ["stoppedNoticeLogic (productAuHostReport())) return logicStoppedRouteBlock"]) assert.ok(x.includes(s), s); }
});


test("format transitions retire previous meter and comparison observations before reusing the view", () => {
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorFormat.cpp",import.meta.url),"utf8"); for (const s of ["liveCompare.formatGeneration.fetch_add (1, std::memory_order_release)", "kirin_hypha_watch_retire_format_observations (hyphaHandle)", "heldFormat.hold (sampleRate, samplesPerBlock)", "spaceLiveTap.prepare (sampleRate)"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/live_compare/LiveCompareAuthority.h",import.meta.url),"utf8"); for (const s of ["restoringState"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/measure/MeasureLayout.h",import.meta.url),"utf8"); for (const s of ["BLOCKED NATIVE FORMAT CHANGED", "BLOCKED PLAN FORMAT CHANGED"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/app_compare/PostAppMatch.h",import.meta.url),"utf8"); for (const s of ["rate != block.rate || channels != block.channels"]) assert.ok(x.includes(s), s); }
});


test("editor dimensions defer to stored 3:2 validation and real display scale", () => {
    { const x=readFileSync(new URL("../juce_shell/src/HyphaObservatoryResizeContract.h",import.meta.url),"utf8"); for (const s of ["{ 300, 200, Density::compact", "{ 900, 600, Density::inspection", "aspectError >= -1 && aspectError <= 1", "magnifiedStep (float displayScale", "editorSizeFromState (int stateVersion"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginEditor.cpp",import.meta.url),"utf8"); for (const s of ["getDisplayForRect (getScreenBounds())", "setDisplayScale (scale)", "setSizeLimits (300, 200"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorState.cpp",import.meta.url),"utf8"); for (const s of ["\"observatory_width\"", "\"observatory_height\"", "hypha::observatory::editorSizeFromState"]) assert.ok(x.includes(s), s); }
});
