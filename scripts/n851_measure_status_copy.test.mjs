import assert from 'node:assert/strict';
import test from 'node:test';
import {readSplitSource as readFileSync} from './h830/read_split_source.mjs';
const src = p => readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
const en = src('measure/MeasureLayout.h');
const jp = src('HyphaJapaneseMeasureStops.cpp');
const cases = [
    [
        "compactBlockText",
        "BLOCKED SONAR NO RECENT PROCESSING",
        "No stopped processing.\nCheck Audio Engine and FX.",
        "停止中の処理が届きません\nAudio EngineとFXを確認"
    ],
    [
        "autoInventoryBlockText",
        "BLOCKED SONAR NO RECENT PROCESSING",
        "Check Audio Engine and FX",
        "Audio EngineとFXを確認"
    ]
];
const block = (name, where) => where.split('static juce::String '+name+' (')[1].split('static juce::String')[0];

for (const [panel,code,english,japanese] of cases) {
    test(panel+' distinguishes '+code,() => {
        const scoped = block(panel,en);
        const enLiteral = JSON.stringify(english);
        const jpLiteral = JSON.stringify(japanese);
        const pos = scoped.indexOf('if (code == '+JSON.stringify(code)+')');
        assert.ok(pos>=0);
        assert.match(scoped.slice(pos).split('if (code ==').slice(1,2)[0],/return /);
        assert.ok(scoped.slice(pos,pos+230).includes('return '+enLiteral+';'));
        assert.ok(jp.includes('{ '+enLiteral+', u8'+jpLiteral+' }'));
        assert.ok(english.split('\n').length<=(panel==='compactBlockText'?2:1));
        assert.ok(japanese.split('\n').length<=(panel==='compactBlockText'?2:1));
        assert.doesNotMatch(english,/ready|start measurement|test commenced/i);
    });
}

test('missing stopped processing and unverified buffer retain different full recovery text',()=>{
    const full=block('blockText',en);
    for (const [code, message] of [
        ['BLOCKED SONAR NO RECENT PROCESSING', 'No stopped audio from Sonar/Cakewalk.\nCheck Audio Engine and enable Always Stream Audio Through FX in Preferences > Audio > Playback and Recording. Keep playback stopped.'],
        ['BLOCKED SONAR DEVICE BUFFER', 'Sonar/Cakewalk I/O buffer is unverified.\nCheck the device buffer in Preferences > Audio > Driver Settings.\nIf Hypha shows Device buffer for AUTO and SIGNAL, confirm that value there. Keep playback stopped.'],
    ]) {
        const branch = full.split('if (code == '+JSON.stringify(code)+')')[1];
        assert.ok(branch?.trimStart().startsWith('return '+JSON.stringify(message)+';'), code);
        assert.ok(jp.includes('{ '+JSON.stringify(message)+', u8"'), code);
    }
});
