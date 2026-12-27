import assert from 'node:assert/strict';
import test from 'node:test';
import {readSplitSource as readFileSync} from './h830/read_split_source.mjs';
const src = p => readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
const layout=src('measure/MeasureLayout.h'), translations=src('HyphaJapaneseMeasureStops.cpp');
const body=(fn)=>layout.split('static juce::String '+fn+' (')[1].split('static juce::String')[0];
const cases=[
    [
        "compactBlockText",
        "BLOCKED AAX RECORDING OR BYPASS",
        "Recording or bypass active.\nStop recording; check bypass.",
        "録音中またはバイパス\n録音を停止し、バイパスを確認"
    ],
    [
        "autoInventoryBlockText",
        "BLOCKED AAX RECORDING OR BYPASS",
        "Check recording and bypass",
        "録音とバイパスを確認"
    ]
];
for (const [panel,code,en,ja] of cases) {
    test(panel+' gives a scoped action for '+code,()=>{
        assert.ok(body(panel).replace(/\s+/g,' ').includes('if (code == '+JSON.stringify(code)+') return '+JSON.stringify(en)+';'));
        assert.ok(translations.includes('{ '+JSON.stringify(en)+', u8'+JSON.stringify(ja)+' }'));
        assert.ok(ja.split('\n').length<=(panel==='compactBlockText'?2:1));
        assert.ok(en.split('\n').length<=(panel==='compactBlockText'?2:1));
    });
}

test('AAX transport, offline, and recording/bypass have independent observed reasons',()=>{
    const ctl=src('signal/ProductController.cpp');
    assert.match(ctl,/wrapperType == wrapperType_AAX && why == PassiveObservation::ReadState::recordingOrBypass[^\n]*\n[^\n]*BLOCKED AAX RECORDING OR BYPASS/);
    assert.match(ctl,/wrapperType == wrapperType_AAX && why == PassiveObservation::ReadState::transport[^\n]*\n[^\n]*return aaxStoppedTransportBlock/);
    assert.match(body('blockText'),/BLOCKED OFFLINE RENDER[^\n]*Render in progress/);
});


test("fixed v236: PRO-TOOLS-AAX normal routing evidence remains distinct", () => {
    { const x=readFileSync(new URL("../juce_shell/src/signal/ProductBlockMessage.h",import.meta.url),"utf8"); for (const s of ["\"BLOCKED AAX TRANSPORT UNCONFIRMED\""]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/measure/MeasureLayout.h",import.meta.url),"utf8"); for (const s of ["BLOCKED AAX NO RECENT PROCESSING", "Dynamic Plugin Processing", "BLOCKED AAX PLAYBACK ENGINE", "H/W Buffer Size"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorState.cpp",import.meta.url),"utf8"); for (const s of ["if (wrapperType == wrapperType_VST3)", "signalMeasureCallback.invalidateForNativeRelease (SignalEnd::stateRestored)"]) assert.ok(x.includes(s), s); }
});


test("ordinary AAX/Windows source stays registered independently of packaged formats", () => {
    { const x=readFileSync(new URL("../juce_shell/CMakeLists.txt",import.meta.url),"utf8"); for (const s of ["FORMATS", "AAX", "PluginProcessor.cpp", "PluginProcessorFormat.cpp", "PluginProcessorLiveCompare.cpp", "PluginProcessorState.cpp"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorState.cpp",import.meta.url),"utf8"); for (const s of ["void KirinHyphaProcessorBase::setStateInformation"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessor.cpp",import.meta.url),"utf8"); for (const s of ["wrapperType_VST3", "supportsProduction (layouts)"]) assert.ok(x.includes(s), s); }
});


test("AU product layout and tail are not inferred from VST3 parameter dispatch", () => {
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessor.cpp",import.meta.url),"utf8"); for (const s of ["supportsProduction (layouts)", "double KirinHyphaProcessorBase::getTailLengthSeconds() const", "wrapperType == wrapperType_VST3 && bypassParam != nullptr", "processBlockBypassed (juce::AudioBuffer<float>"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorState.cpp",import.meta.url),"utf8"); for (const s of ["sizeInBytes", "liveCompare.authority.restoringState()"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorHostClock.cpp",import.meta.url),"utf8"); for (const s of ["wrapperType_AudioUnit", "wrapperType_VST3"]) assert.ok(x.includes(s), s); }
});
