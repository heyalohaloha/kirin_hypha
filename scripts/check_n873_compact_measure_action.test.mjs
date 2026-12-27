import assert from 'node:assert/strict';
import {readSplitSource as readFileSync} from './h830/read_split_source.mjs';
import { test } from 'node:test';

const source = (name) => readFileSync(new URL('../juce_shell/src/' + name, import.meta.url), 'utf8');
const layout = source('measure/MeasureLayout.h');
const cabinet = source('HyphaJapaneseMeasureStops.cpp');
const body = layout.split('static juce::String autoInventoryBlockText')[1]
    .split('static juce::String blockText')[0];

test('compact AUTO recovery offers an action before the detailed reason is opened', () => {
    const explicit = [...body.matchAll(/if\s*\(code == "([^"]+)"\)\s*return "([^"]+)";/g)];
    assert.ok(explicit.length >= 20);
    // Stop (v33z157 N932, v33z178 N949), Close (v33z158) and Use (v33z194 N965) are also actions first.
    for (const [, status, label] of explicit)
        assert.match(label, /^(?:Check|Open|Try|Keep|Choose|Select|Stop|Close|Use|Wait|Reopen|Restore|Turn on|Turn off|Turn PRE's bypass off) ?/, status);
    assert.equal(explicit.find(([, status]) => status === 'BLOCKED SONAR DEVICE BUFFER')?.[2],
        'Open Driver Settings');
    assert.match(cabinet, /{ "Open Driver Settings", u8"デバイスの設定を開く" }/);
    assert.match(layout, /if \(code == "BLOCKED SONAR DEVICE BUFFER"\)\s*return "Sonar\/Cakewalk I\/O buffer is unverified\.\\nCheck the device buffer in Preferences > Audio > Driver Settings\.\\nIf Hypha shows Device buffer for AUTO and SIGNAL, confirm that value there\. Keep playback stopped\."/);
    assert.match(body, /return blockText \(code\);/);
});

test('common stop reasons keep their distinct next operation at compact AUTO', () => {
    const cases = [["BLOCKED PAIR", "Select PRE in POST"], ["BLOCKED STOPPED PAIR", "Choose PRE again"], ["BLOCKED PRE UNAVAILABLE", "Check PRE and POST"], ["BLOCKED NATIVE FORMAT CHANGED", "Wait for Start"], ["BLOCKED OFFLINE RENDER", "Wait for render to end"], ["BLOCKED OUTPUT", "Wait for audio to end"], ["BLOCKED AU RECORDING OR BYPASS", "Stop recording; check bypass"], ["BLOCKED AU FORMAT", "Check rate and channels"], ["BLOCKED AU LOGIC BUFFER", "Check Logic audio output"], ["BLOCKED LOGIC DUPLICATE PRE", "Use a new PRE instance"], ["BLOCKED LOGIC DUPLICATE POST", "Use a new POST instance"]];
    const cabinet3 = cabinet + source('HyphaJapaneseObservatory.cpp');
    for (const [code, label] of cases) {
        const branch = 'if (code == ' + JSON.stringify(code) + ') return ' + JSON.stringify(label) + ';';
        assert.ok(body.includes(branch), code);
        assert.ok(cabinet3.includes('{ ' + JSON.stringify(label) + ', u8"'), label);
    }
});


test("new stopped AUTO labels are covered by the existing native compact typography contract", () => {
    { const x=readFileSync(new URL("../juce_shell/tests/MeasureStopReasonWrapContract.h",import.meta.url),"utf8"); for (const s of ["autoReasons[]", "shownWrappedHeight (text, autoFace, 254", "forEditor (300, 200)", "\"BLOCKED LOGIC DUPLICATE POST\""]) assert.ok(x.includes(s), s); }
});

test('N1059 catalog assigns separate keys for compact PRE action and LISTEN notice', () => {
    const notices = source('HyphaJapaneseNotices.cpp');
    assert.match(cabinet, /\{ "Choose PRE again", u8"PREを再選択" \}/);
    assert.doesNotMatch(cabinet, /\{ "Select PRE again",/);
    assert.match(notices, /\{ "Select PRE again", u8"PREを再選択します" \}/);
    assert.doesNotMatch(notices, /\{ "Choose PRE again",/);
});


test("N1066 stopped manuals distinguish waiting for render and selecting the current PRE", () => {
    { const x=readFileSync(new URL("../docs/manual/measure_stopped.md",import.meta.url),"utf8"); for (const s of ["**Choose PRE again**", "**Wait for render to end**", "**Check empty instrument track**"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../docs/manual/measure_stopped.ja.md",import.meta.url),"utf8"); for (const s of ["**PREを再選択**", "**書き出し終了まで待機**", "**空の音源トラックを確認**"]) assert.ok(x.includes(s), s); }
});
