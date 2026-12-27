import assert from 'node:assert/strict';
import test from 'node:test';
import {readSplitSource as readFileSync} from './h830/read_split_source.mjs';
const src = p => readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
const layout=src('measure/MeasureLayout.h'), translations=src('HyphaJapaneseMeasureStops.cpp');
const body=(fn)=>layout.split('static juce::String '+fn+' (')[1].split('static juce::String')[0];
const cases=[
    [
        "compactBlockText",
        "BLOCKED REAPER NO RECENT PROCESSING",
        "Keep REAPER in front.\nCheck Run FX when stopped.",
        "REAPERを前に出したままにします\nRun FX when stoppedも確認します"
    ],
    [
        "autoInventoryBlockText",
        "BLOCKED REAPER NO RECENT PROCESSING",
        "Keep REAPER in front",
        "REAPERを前に出したままにします"
    ]
];
for (const [panel,code,en,ja] of cases) {
    test(panel+' gives a scoped action for '+code,()=>{
        assert.ok(body(panel).includes('if (code == '+JSON.stringify(code)+')\n            return '+JSON.stringify(en)+';'));
        assert.ok(translations.includes('{ '+JSON.stringify(en)+', u8'+JSON.stringify(ja)+' }'));
        assert.ok(ja.split('\n').length<=(panel==='compactBlockText'?2:1));
        assert.ok(en.split('\n').length<=(panel==='compactBlockText'?2:1));
    });
}

test('REAPER AU, VST3 stopped FX, and observed device buffer explanations are not merged',()=>{
    const full=body('blockText');
    assert.match(full,/BLOCKED REAPER NO RECENT PROCESSING[^\n]*\n[^\n]*Run FX when stopped/);
    assert.match(full,/BLOCKED REAPER DEVICE BUFFER[^\n]*\n[^\n]*render block size is not the device buffer/);
    assert.match(full,/BLOCKED REAPER AU DEVICE SOURCE[^\n]*\n[^\n]*Audio > Device/);
});


test("fixed v236: REAPER-FAMILY normal routing evidence remains distinct", () => {
    { const x=readFileSync(new URL("../juce_shell/src/signal/HostBuffer.cpp",import.meta.url),"utf8"); for (const s of ["reaperVst3DisplayName (h.wrapper, name)", "evidence.source = BufferSource::reaper"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/measure/MeasureLayout.h",import.meta.url),"utf8"); for (const s of ["BLOCKED REAPER FAMILY", "BLOCKED REAPER AU DEVICE SOURCE", "BLOCKED REAPER NO RECENT PROCESSING", "Run FX when stopped", "a render block size is not the device buffer."]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessor.cpp",import.meta.url),"utf8"); for (const s of ["processBlockBypassed (juce::AudioBuffer<double>"]) assert.ok(x.includes(s), s); }
});
