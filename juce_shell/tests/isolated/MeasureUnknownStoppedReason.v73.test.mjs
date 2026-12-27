import assert from 'node:assert/strict';
import { test } from 'node:test';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

const root = process.env.HN_N1653_ROOT ?? fileURLToPath(new URL('../../../',import.meta.url));
const read = file => readFileSync(`${root}/${file}`, 'utf8');
const layout = read('juce_shell/src/measure/MeasureLayout.h') + read('juce_shell/src/measure/MeasureLayoutAutoInventoryTextPart.h');
const keys = read('juce_shell/src/HyphaJapaneseObservatory.cpp') + read('juce_shell/src/HyphaJapaneseMeasureStops.cpp');
const ja = new Map([...keys.matchAll(/\{\s*("(?:\\.|[^"])*"),\s*u8("(?:\\.|[^"])*")\s*\}/g)].map(m=>[JSON.parse(m[1]),JSON.parse(m[2])]));
const knownPair='Not ready to measure yet. Keep playback stopped.\nIf a quiet test signal cannot pass, check gates, expanders or sleeping plug-ins.';
const en='Getting ready. Keep the DAW stopped.\nThe button turns on when ready.';
const jp='測定の準備中です。DAW は停止のまま。\n準備ができるとボタンが押せます。';
function selector(name) {
  const start=layout.indexOf(`static juce::String ${name} (`);
  assert.ok(start>=0);
  const b=layout.slice(start).split('\n    }')[0];
  const branches = [...b.matchAll(/if \(([^\n]*?\bcode\b[\s\S]*?)\)\s*return\s+("(?:\\.|[^"])*"|[a-zA-Z]+BlockText \(code\)|blockText \(code\));/g)]
    .map(m=>[[...m[1].matchAll(/"(BLOCKED [^"]+)"/g)].map(n=>n[1]),m[2]]);
  const fallback=[...b.matchAll(/^[ \t]+return\s+("(?:\\.|[^"])*"|blockText \(code\));/gm)].at(-1)?.[1];
  assert.ok(fallback, name);
  return {branches,fallback,body:b};
}
const paths=['blockText','compactBlockText','autoInventoryBlockText'];
function render(code,name) {
  const {branches,fallback}=selector(name);
  const target=branches.find(([codes])=>codes.includes(code))?.[1]??fallback;
  if (target.startsWith('"')) return JSON.parse(target);
  return render(code,target.split(' ')[0]);
}
const groups={
  'BLOCKED PAIR':['not paired','Select PRE in POST'],
  'BLOCKED ADMISSION':['Preparing stopped measurement','Keep playback stopped'],
  'BLOCKED REAPER FAMILY':['REAPER format','PRE and POST formats'],
  'BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY':['Mac output buffer verified','Use SOUND'],
  'BLOCKED VST CALLBACK SIZE CHANGING':['Audio blocks are changing','Keep the settings'],
  'BLOCKED PLAN LISTEN ONLY':['reads a saved result','reads a saved result'],
  'BLOCKED PLAN':['plan unverified','plan unverified'],
  'BLOCKED SIGNAL OUTPUT':['still muting','test output'],
  'BLOCKED PENDING':['status unverified','status unverified'],
};
test('unknown, empty and future code do not imply a PRE selection problem in any surface',()=>{
  for(const code of ['', 'BLOCKED SAFE UNKNOWN FIXTURE','not checked']) for(const k of paths)assert.equal(render(code,k),en);
});
test('ja and en can identify the same ordinary unknown state in two short lines',()=>{
  assert.equal(ja.get(en),jp);
  for(const text of [en,jp]){
    const lines=text.split('\n');
    assert.equal(lines.length,2);
    for(const l of lines) assert.ok([...l].length<42);
    assert.doesNotMatch(text,/\d+|PRE|測定を開始|Start/);
  }
});
test('ordinary known observations remain specific; blocked vs preparing are not merged',()=>{
  for(const [code,[full,auto]] of Object.entries(groups)){
    assert.ok(render(code,paths[0]).includes(full),code);
    assert.ok(render(code,paths[2]).includes(auto),code);
  }
  assert.equal(render('BLOCKED CONTROL',paths[0]),knownPair);
  assert.notEqual(render('BLOCKED PAIR',paths[0]),en);
});
test('existing native target still requires complete translated text above the save strip',()=>{
  const front = read('juce_shell/tests/MeasurePanelCheck.h');
  assert.match(front,/width \* 2 \/ 3/);
  assert.match(front,/\{ 300, 900 \}/);
  assert.match(front,/completeGuidanceAbove \(log, i18n::tr \("Getting ready\. Keep the DAW stopped\.\\nThe button turns on when ready\."\)/);
});
test('same normal tooltip, compact painter and AUTO inventory bindings remain in source',()=>{
  if(process.env.HN_N1653_MINIMAL==='1')return;
  assert.match(read('juce_shell/src/HyphaObservatoryMeasure.h'),/const auto why = [^\n]*::blockText/);
  assert.match(read('juce_shell/src/measure/SignalPlanPainter.cpp'),/::compactBlockText/);
  assert.match(read('juce_shell/src/measure/MeasurePlanControlsLayout.h'),/::autoInventoryBlockText/);
});
test('all known direct BLOCKED strings remain exact vs fixed stock; no gate/source changes',()=>{
  const baseRoot=process.env.HN_N1653_BASELINE;
  if (!baseRoot) return; // Native library sources not needed for ordinary standalone use.
  const baseline=readFileSync(`${baseRoot}/juce_shell/src/measure/MeasureLayout.h`,'utf8');
  const norm=s=>s.replace(/^ {8}return "(?:In POST, select the PRE just before it on the measurement track\. Keep playback stopped and wait for Start\.|Getting ready\. Keep the DAW stopped\.\\nThe button turns on when ready\.)";$/gm,'        return "display-only unknown";');
  assert.equal(norm(layout),norm(baseline));
});
if(process.env.HN_N1653_TABLE==='1'){
  const codes=[...new Set(paths.flatMap(p=>selector(p).branches.flatMap(b=>b[0])))].sort();
  const field=s=>s?.replaceAll('\n',' / ')??'要別カタログ確認';
  for(const row of [...codes,'未認識・空']) {
    const e=render(row,paths[0]), c=render(row,paths[1]), a=render(row,paths[2]);
    console.log(['BLOCKMAP',row,field(e),field(ja.get(e)),field(c),field(a)].join('\t'));
  }
}
