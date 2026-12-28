import assert from 'node:assert/strict';
import { test } from 'node:test';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
const root = process.env.HN_N1653_ROOT ?? fileURLToPath(new URL('../../../', import.meta.url));
const load = name => readFileSync(root + '/juce_shell/src/' + name, 'utf8');
const layout = load('measure/MeasureLayout.h');
const view = load('HyphaObservatoryMeasure.h').split('juce::String signalStartNotice (')[1].split('juce::String signalMenuStartLabel')[0];
const compact = layout.split('static juce::String compactBlockText (')[1].split('static juce::String startBlockText')[0]; // menu rows use the compact text, not the Start button's (H780)
const full = layout.split('static juce::String blockText (')[1];
const ja = new Map([...['HyphaJapaneseMeasureStops.cpp','HyphaJapaneseObservatory.cpp'].map(load).join('\n')
    .matchAll(/\{\s*("(?:\\.|[^"])*"),\s*u8("(?:\\.|[^"])*")\s*\}/g)].map(m=>[JSON.parse(m[1]),JSON.parse(m[2])]));
const rows = [
    ['BLOCKED STOPPED HOST NOT LISTED','No stopped test for this DAW/format.','このDAWと形式は停止中測定に未対応','Play for SOUND. For apps, try APP.','再生音の測定はSOUND、アプリ比較はAPP'],
    ['BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY','Stopped size unconfirmed.','停止中の処理サイズは未確認','use SOUND','SOUNDで'],
    ['BLOCKED CUBASE READING PAIR','Checking PRE and POST.','PREとPOSTを確認中','Keep playback stopped','停止したまま'],
    ['BLOCKED VST CALLBACK SIZE CHANGING','Processing size is changing.','処理サイズが安定していません','settings and wait','設定を変更せず'],
    ['BLOCKED WIN SIGNAL FAMILY','Stopped SIGNAL unverified.','停止中SIGNALは未確認','SOUND','SOUNDで'],
    ['BLOCKED WIN SIGNAL CLOCK','Stopped timing unverified.','停止中の時刻は未確認','SOUND','SOUNDで'],
    ['BLOCKED WIN SIGNAL BUFFER','Device buffer unverified.','オーディオのバッファは確認していません。','SOUND','SOUNDで'],
];
function token(code) { return code === rows[0][0] ? 'unverifiedStoppedCopy' : JSON.stringify(code); }
function textOf(code, store=compact) {
    const key = 'code == '+token(code);
    const tail = store.split(key)[1];
    const match = tail?.match(/^\)\s*return\s+("(?:\\.|[^"])*")/);
    if (match) return JSON.parse(match[1]);
    return store === compact ? textOf(code, full) : null;
}
const marked = view.split('// On these rows')[1]?.split('return text.replace')[0] ?? '';
function menu(code, useJa) {
    const english = textOf(code);
    const phrase = useJa ? ja.get(english) : english;
    assert.ok(phrase,code+' translation');
    return marked.includes('code == '+(code === rows[0][0] ? 'measure_face::unverifiedStoppedCopy' : token(code)))
        ? phrase.replaceAll('\n',' / ') : phrase.split('\n').at(-1);
}
for (const [code, en, jp, nextEn, nextJp] of rows) test(code+' keeps cause and next action on the same disabled menu row',()=>{
    for (const [loc, cause, next] of [[false,en,nextEn],[true,jp,nextJp]]) {
        const rendered=menu(code,loc);
        assert.ok(rendered.includes(cause), rendered);
        assert.ok(rendered.includes(next), rendered);
        assert.doesNotMatch(rendered,/\n|BLOCKED /);
        assert.ok([...rendered].length<=75, rendered);
    }
});
test('other measurement and explicit playback remain ordinary existing labels; no selection is not changed',()=>{
    for(const loc of [false,true]){
        const other=menu('BLOCKED OTHER MEASUREMENT',loc);
        const playing=menu('BLOCKED PLAYING',loc);
        assert.ok(other.includes(loc?'別の測定':'other measurement'));
        assert.equal(playing,(loc?ja.get(textOf('BLOCKED PLAYING')):textOf('BLOCKED PLAYING')).split('\n').at(-1));
    }
    assert.match(view,/if \(! hasSelectedPlan\(\)\) return i18n::tr \("Select the measurement plan again"\);/);
});
test('same ordinary selected plan, full notice, AUTO summary and existing control binding',()=>{
    const source=load('PluginEditorOperations.cpp');
    assert.match(source,/ready \? observatoryView.signalMenuStartLabel\(\)[\s\S]{0,220}signalStartNotice \(true, processorRef.signalProductTransientBlock\(\)\), ready\)/);
    assert.match(view,/if \(! menu\)\s*return i18n::tr \(measure_face::MeasureLayout::blockText \(code\)\);/);
    assert.match(load('measure/MeasurePlanControlsLayout.h'),/MeasureLayout::autoInventoryBlockText \(copyCode\)/);
    assert.match(view,/code == "BLOCKED ADMISSION"\) return refusalText \(false\);/);
    assert.match(load('measure/MeasureStartRequest.h'),/signalStillMuted && signalStillMuted\(\) \? "Measurement has not started. POST stays muted."\s*: measure_face::MeasureLayout::rejectedRequest \(automatic\)/);
});
test('registered presentation fixtures stay under source limits with older AUTO entry',()=>{
    const src = path => readFileSync(root+'/juce_shell/tests/'+path+'.h','utf8');
    const panel=src('MeasurePanelCheck'), history=src('MeasurePanelResultHistoryFixture');
    const detached=src('StoppedSignalMenuReasonFixture');
    for (const [name,text] of Object.entries({panel,history,detached})) {
        assert.ok(text.trimEnd().split('\n').length<=500,name);
    }
    assert.match(panel,/#include "..\/src\/HyphaKirinPopupMenu.h"/);
    assert.match(history,/#include "StoppedSignalMenuReasonFixture.h"/);
    for (const name of ['verifyPassiveSignalPlanReason','verifyStoppedSignalMenuReason']) {
        assert.equal(history.split(name+'();').length,2,name+' registration exactly once');
        assert.equal(detached.split('inline void '+name+'()').length,2,name+' definition exactly once');
    }
    if(process.env.HN_N1653_EXPECT_JOBS14==='1')
        assert.equal(history.split('verifyCurrentSaveHistoricalOpenAndCompareStaySeparate();').length,2);
});
