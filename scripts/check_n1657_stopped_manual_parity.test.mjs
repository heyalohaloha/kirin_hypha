import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read = p => readFileSync(new URL('../' + p, import.meta.url), 'utf8');
const en = read('docs/manual/measure_stopped.md');
const ja = read('docs/manual/measure_stopped.ja.md');
const layout = read('juce_shell/src/measure/MeasurePlanControlsLayout.h')
  + read('juce_shell/src/measure/MeasureAutoPlanChoice.h');
const paint = read('juce_shell/src/measure/AutoInventoryPainter.cpp');
const recipe = read('crates/kirin_measure/src/measure_auto_refinement.rs');
const section = (text, from, to) => text.split(from)[1]?.split(to)[0] ?? '';

test('three start steps, watching the master meter at the press, and a local save notice', () => {
  for (const [d, end, keep, silent, saved] of [
    [en, '### AUTO plans', /[Ss]top playback and recording/, /watch the DAW master meter/, /local save notice/],
    [ja, '### AUTOの計画', /再生と録音を止めます/, /DAWのマスターメーターを見ながら/, /保存の知らせ|保存通知/],
  ]) {
    const start = section(d, '<a id="start"></a>', end);
    const steps = [...start.matchAll(/^(\d)\. (.+)/gm)];
    assert.deepEqual(steps.map(m => Number(m[1])), [1, 2, 3]);
    assert.match(steps[0][2], keep);
    assert.match(steps[2][2], silent);
    assert.match(d, saved);
  }
});

test('fixed plan counts with timing ranges and FULL-only distortion plus noise', () => {
  assert.match(recipe, /\(AutoPlan::Quick, 34, 9, 8\), \(AutoPlan::Full, 184, 145, 13\)/);
  assert.match(recipe, /assert_eq!\(thdn.is_some\(\), plan == AutoPlan::Full\)/);
  for (const [d, quickTime, fullTime, exclusive] of [
    [en, 'About 7 min', 'About 30 min', /THD\+N[^.]+only in FULL/],
    [ja, '約7分', '約30分', /THD\+NはFULLだけ/],
  ]) {
    assert.ok(d.includes('| QUICK | 34 | ' + quickTime + ' |'));
    assert.ok(d.includes('| FULL | 184 | ' + fullTime + ' |'));
    assert.match(d, exclusive);
  }
});

test('plan duration, current ETA and updating all stay separate', () => {
  assert.match(layout, /i18n::tr \("about \{minutes\} min"\)/);
  assert.match(paint, /Time::plan[\s\S]*Time::updating[\s\S]*Estimated time left/);
  assert.match(en, /planned time is not a finish-time guarantee[\s\S]{0,250}Time left: updating/);
  assert.match(ja, /予定時間は完了時刻の保証ではありません[\s\S]{0,220}残り時間更新中/);
});

test('only the evidenced configurations are in the ordinary table', () => {
  const e = section(en, '### Configurations with stopped-measurement records', '<a id="pair"></a>');
  const j = section(ja, '### 停止測定の対象構成', '<a id="pair"></a>');
  const rows = s => [...s.matchAll(/^\| ([^\n|]+) \| ((?:Mac|Windows) *[／/] *\w+) \|/gm)]
    .map(([, name, format]) => [name.replace(/\s/g, '').replace('／', '/'), format.replace(/\s/g, '').replace('／', '/')]);
  const names = [['LogicPro','Mac/AU'], ['Cubase','Windows/VST3'], ['Cakewalk/Sonar','Windows/VST3'], ['REAPER','Mac/VST3'], ['REAPER','Windows/VST3'], ['StudioPro','Mac/AU'], ['StudioPro','Mac/VST3'], ['StudioPro','Windows/VST3'], ['ProTools','Mac/AAX'], ['ProTools','Windows/AAX'], ['Live','Mac/VST3'], ['BitwigStudio','Mac/VST3']];
  assert.deepEqual(rows(e), names);
  assert.deepEqual(rows(j), names);
  assert.match(e, /does not confirm start, finish or save/);
  assert.match(j, /今回の開始・完走・保存[^。\n]*示しません/);
});

test('mute after an early stop returns by the notice or by playing; a finished run returns by itself', () => {
  const e = section(en, '<a id="transport"></a>', '<a id="device"></a>');
  const j = section(ja, '<a id="transport"></a>', '<a id="device"></a>');
  assert.match(e, /When a run finishes, POST returns to normal output by itself/);
  assert.match(e, /When PRE is confirmed stopped[^\n]+play the DAW for a total of 4 seconds and the output returns/);
  assert.match(e, /When PRE cannot be confirmed stopped, playing alone does not restore the output: press[^\n]+once/);
  assert.match(j, /最後まで測り終えると、POSTの出力は自動で戻ります/);
  assert.match(j, /PREが止まったと確かめられた時は[^\n]+4秒再生すると、音が戻ります/);
  assert.match(j, /確かめられない時は、再生だけでは戻りません。[^\n]+1回押すか/);
  assert.match(e, /long delays, parallel paths or external hardware/);
  assert.match(j, /長いディレイ、並列の経路、外の機器/);
});

test('resume is an explicit action; Lens, old file and completion remain separate', () => {
  assert.match(layout, /resume \? i18n::tr \("Resume"\)/);
  assert.match(en, /measurement does not resume automatically/);
  assert.match(ja, /自動で測定を再開するわけではありません/);
  assert.match(en, /Opening it does not resume AUTO/);
  assert.match(ja, /ファイルを開いても測定の続きは始まりません/);
  assert.match(en, /\*\*Measurement finished\*\* with \*\*Gaps\*\*/);
  assert.match(ja, /\*\*測定完了\*\* と \*\*欠測\*\*/);
});

test('translated missing-item distinctions match the current painter; no zero substitution', () => {
  assert.match(paint, /Items with nothing to measure \{count\}/);
  assert.match(paint, /Unread items \{count\}/);
  assert.match(en, /Items with nothing to measure/);
  assert.match(en, /blank CSV value means not measured, not zero/);
  assert.match(ja, /測る物が見つからなかった項目/);
  assert.match(ja, /欠測値は空欄（0ではありません）/);
});

test('old host/help anchors remain stable in both languages', () => {
  const anchors = d => [...d.matchAll(/<a id="([a-z-]+)"><\/a>/g)].map(m => m[1]).sort();
  const expected = ['cubase','device','logic','pair','plan','pro-tools','reaper','sonar','start','studio','studio-pro','transport'];
  assert.deepEqual(anchors(en), expected);
  assert.deepEqual(anchors(ja), expected);
  assert.match(en, /\[日本語\]\(measure_stopped\.ja\.md\)/);
  assert.match(ja, /\[English\]\(measure_stopped\.md\)/);
});

test('AUTO and SIGNAL explain two presses and reserve one press for a verified serial route', () => {
  const english = section(en, '### Why a second press', '### While it runs');
  const japanese = section(ja, '### もう 1 回押すのはなぜ', '### 測っている間');
  for (const [text, serial, silent, repeat] of [
    [english, /PRE comes before a single POST[\s\S]*no parallel effects/, /master confirms silence/, /same routing, pair and plan/],
    [japanese, /PRE と 1 つの POST がこの順に直列[\s\S]*並列のエフェクト/, /マスターの Hypha が無音/, /同じ計画/],
  ]) {
    assert.match(text, /−60.*−40/);
    assert.match(text, serial);
    assert.match(text, silent);
    assert.match(text, repeat);
  }
  assert.match(english, /cannot verify a single output, even a quiet plan needs two presses/);
  assert.match(japanese, /出口を1つと確認できない時は、音量の上限が低くても2回/);
  assert.doesNotMatch(en, /confirmation shown at each stage|press \*\*QUICK\*\* on screen to switch/i);
  assert.doesNotMatch(ja, /段階ごとに表示される確認|QUICK\*\* を押すと \*\*FULL/);
  assert.match(en, /## SIGNAL \(one test sound\)[\s\S]*?3\. Watch the master meter as you press \*\*Check −60 dBFS\*\*.*If prompted, press \*\*Start measurement\*\* only if the meter stayed still and you heard nothing/);
  assert.match(ja, /## SIGNAL（1 つの音で測る）[\s\S]*?3\. マスターのメーターを見ながら \*\*確認 −60 dBFS\*\* を押します。.*問いが出たら、.*だけ \*\*測定開始\*\*/);
  assert.match(en, /#### The AUTO run and its files[\s\S]*\*\*Check −60 dBFS\*\*[\s\S]*\*\*Start measurement\*\*/);
  assert.match(ja, /#### AUTOの進み方と保存先[\s\S]*\*\*確認 −60 dBFS\*\*[\s\S]*\*\*測定開始\*\*/);
});

test('watch both quiet pilots and stop on a leak without waiting for the prompt', () => {
  for (const text of [
    section(en, '### Why a second press', '### While it runs'),
    section(en, '## SIGNAL (one test sound)', '## SOUND (compare loudness with your song)'),
  ]) {
    assert.match(text, /Watch the master meter.*\*\*Check −60 dBFS\*\*/);
    assert.match(text, /If the meter moves or you hear a sound, press \*\*Stop\*\* immediately/);
    assert.ok(text.indexOf('**Stop**') < text.indexOf('**Start measurement**'));
  }
  for (const text of [
    section(ja, '### もう 1 回押すのはなぜ', '### 測っている間'),
    section(ja, '## SIGNAL（1 つの音で測る）', '## SOUND（曲で大きさを比べる）'),
  ]) {
    assert.match(text, /マスターのメーターを見ながら \*\*確認 −60 dBFS\*\*/);
    assert.match(text, /メーターが動くか音が聞こえたら、すぐに \*\*停止\*\*/);
    assert.ok(text.indexOf('**停止**') < text.indexOf('**測定開始**'));
  }
  assert.doesNotMatch(en, /Otherwise press \*\*Stop\*\*/);
});
