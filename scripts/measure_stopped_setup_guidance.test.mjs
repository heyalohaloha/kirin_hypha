import {readSplitSource as readFileSync} from './h830/read_split_source.mjs';
import assert from 'node:assert/strict';
import test from 'node:test';
const load = file => readFileSync(new URL('../juce_shell/src/'+file, import.meta.url), 'utf8');
test('stopped setup for both modes agrees with Logic admission; SOUND is separately a playing mode', () => {
    const setup=load('HyphaMeasureModeControls.h'), catalog=load('HyphaJapaneseObservatory.cpp');
    const generic="Leave playback stopped. Use one quiet measurement track with PRE before POST.";
    const logic="Logic: use an empty software instrument track, not Stereo Out. In other DAWs, use a track that processes while stopped.";
    for (const key of [generic,logic]) { assert.ok(setup.includes(key)); assert.ok(catalog.includes(key)); }
    assert.match(setup,/const auto automatic = [^;]*setup/);
    assert.match(setup,/const auto signal = [^;]*setup/);
    assert.doesNotMatch(setup,/const auto sound = [^;]*setup/);
    assert.match(load('measure/MeasureLayout.h'),/No stopped audio from Logic\. Select the empty software instrument track \(not Stereo Out\), with PRE then POST enabled\. Leave playback stopped; wait for Start\./);
    for (const family of ['Logic','REAPER','Cubase','Studio Pro','Sonar','Pro Tools'])
        assert.ok(load('measure/MeasureLayout.h').includes(family));
});

test('the blocked REAPER format is not a blanket incompatibility or permission to start', () => {
    const layout=load('measure/MeasureLayout.h'), copy=load('HyphaJapaneseMeasureStops.cpp');
    const branches = [...layout.matchAll(/if \(code == "BLOCKED REAPER FAMILY"\)\s*return "([^"]+)";/g)].map(x=>x[1]);
    assert.deepEqual(branches, [
      'REAPER format not confirmed.\\nCheck PRE and POST formats.',
      'Check PRE and POST formats',
      'This REAPER format is not confirmed for stopped AUTO or SIGNAL. Check that PRE and POST use the same plug-in format in this project. Pause playback and recording; wait for Start.',
    ]);
    for (const text of branches) assert.ok(copy.includes('{ "'+text+'", u8"'));
    assert.ok(copy.includes('REAPERの形式は未確認'));
    assert.match(layout, /if \(code == "BLOCKED REAPER NO RECENT PROCESSING"\)/);
    assert.match(layout, /if \(code == "BLOCKED REAPER DEVICE BUFFER"\)/);
    const doc = lng => readFileSync(new URL('../docs/manual/measure_stopped' + lng + '.md', import.meta.url), 'utf8');
    assert.match(doc(''), /Matching formats alone do not establish that a run can start/);
    assert.match(doc('.ja'), /この表示だけでは測定できるとは判断できません/);
});

test('playing and Logic non-quiet: short reason, separate action and Japanese are retained', () => {
    const lay=load('measure/MeasureLayout.h'), ja=load('HyphaJapaneseMeasureStops.cpp');
    const compact=lay.split('static juce::String compactBlockText')[1].split('static juce::String autoInventoryBlockText')[0];
    const auto=lay.split('static juce::String autoInventoryBlockText')[1].split('static juce::String blockText')[0];
    for (const [code, signal, autoAction] of [
        ['BLOCKED PLAYING', 'Playback is running.\\nStop playback; wait for Start.', 'Stop playback; wait for Start'],
        ['BLOCKED AU LOGIC PLAYING', 'Logic is playing.\\nStop playback; use the empty track.', 'Stop playback; use the empty track'],
        ['BLOCKED LOGIC PRE CHECK NOT QUIET', 'Sound during silence check.\\nStop the measurement track input.', 'Stop measurement track input'],
    ]) {
        assert.ok(compact.includes('if (code == "' + code + '") return "' + signal + '";'));
        assert.ok(auto.includes('if (code == "' + code + '") return "' + autoAction + '";'));
        assert.ok(ja.includes('{ "' + signal + '", u8"'));
        assert.ok(ja.includes('{ "' + autoAction + '", u8"'));
    }
    for (const code of ['BLOCKED AU LOGIC PLAYING', 'BLOCKED LOGIC PRE CHECK NOT QUIET'])
        assert.ok(lay.split('static juce::String blockText')[1].includes('if (code == "' + code + '")'));
    assert.match(load('signal/ProductAuClockReason.h'), /case State::playing: return "BLOCKED PLAYING"/);
    assert.match(load('signal/ProductControllerObserve.h'), /why == PassiveObservation::ReadState::playing[\s\S]{0,270}BLOCKED AU LOGIC PLAYING/);
});

test('Logic stopped guidance never tells the user to close Logic', () => {
 const compact=load('measure/MeasureLayout.h');
 const full='Logic is playing. Stop playback. Select an empty software instrument track with PRE then POST, not Stereo Out.';
 assert.ok(compact.includes(full));
 assert.doesNotMatch(compact,/Stop Logic;/);
 assert.ok(load('HyphaJapaneseMeasureStops.cpp').includes('再生を停止し、空の音源トラックを選択'));
});

test('same stopped host condition names the same next operation: SIGNAL, AUTO, and JA', () => {
  const layout=load('measure/MeasureLayout.h');
  const [signal,auto]=layout.split(/static juce::String (?:compactBlockText|autoInventoryBlockText|blockText)/).slice(1,3);
  const catalogs=load('HyphaJapaneseMeasureStops.cpp')+load('HyphaJapaneseObservatory.cpp');
  for (const [code,en,ja,action] of [["BLOCKED SONAR DEVICE BUFFER", "I/O buffer unverified.\nOpen Driver Settings.", "オーディオのバッファは確認していません。\nデバイスの設定を開くと確認できます。", "Open Driver Settings"], ["BLOCKED CUBASE DEVICE BUFFER", "Cubase buffer unverified.\nCheck Studio Setup.", "Cubaseのバッファを確認していません。\nStudio Setupを確認すると開始できます。", "Check Studio Setup"], ["BLOCKED LOGIC ROUTE", "Logic route unconfirmed.\nEmpty instrument track, not Stereo Out.", "Logicの測定経路は未確認\n空の音源トラック（Stereo Out以外）", "Use empty instrument track"], ["BLOCKED AU LOGIC STOPPED CALLBACK", "No stopped audio from Logic.\nEmpty instrument track, not Stereo Out.", "Logicの停止中処理が未着\n空の音源トラック（Stereo Out以外）", "Check empty instrument track"], ["BLOCKED CUBASE NO RECENT PROCESSING", "No stopped processing.\nTurn on track Monitor.", "停止中の処理が届きません\n「モニタリング」をオンに", "Turn on track Monitor"], ["BLOCKED REAPER DEVICE BUFFER", "Device buffer unconfirmed.\nCheck Audio > Device.", "オーディオのバッファを確認していません。\nAudio > Deviceを確認すると開始できます。", "Check Audio > Device"], ["BLOCKED AAX NO RECENT PROCESSING", "No stopped processing.\nTurn off Dynamic Plugin Processing.", "停止中の処理が届きません\nDynamic Plugin Processing をオフにします", "Turn off Dynamic Plugin Processing"]]) {
    const has=(body,x)=>new RegExp('if \\(code == '+JSON.stringify(code)+'\\)\\s+return\\s+').exec(body)
          && body.split('if (code == '+JSON.stringify(code)+')')[1].trimStart().startsWith('return '+JSON.stringify(x)+';');
    assert.ok(has(signal,en),code+' SIGNAL'); assert.ok(has(auto,action),code+' AUTO');
    assert.ok(catalogs.includes('{ '+JSON.stringify(en)+', u8'+JSON.stringify(ja)+' }'),code+' JA');
    assert.equal(en.split('\n').length,2); assert.equal(ja.split('\n').length,2);
  }
});
