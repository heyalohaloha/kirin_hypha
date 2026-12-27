import {readSplitSource} from './h830/read_split_source.mjs';
import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const read=n=>readSplitSource(path.join(root,'juce_shell/src',n),'utf8');
test('SIGNAL direct start presents the same disabled reason to press, tooltip, and accessibility',()=>{
 const s=read('HyphaObservatoryMeasure.h');
 assert.match(s,/const bool startAvailable = askBuffer \|\| \(ready && generation != 0 && ! hasSelectedPlan\(\)\)/);
 assert.match(s,/startAvailable \? i18n::tr \("Start SIGNAL measurement"\) : blockedStart/);
 assert.match(s,/signalStart.setTitle \(startAvailable \? signalStart.getButtonText\(\) : blockedStart\)/);
 assert.match(s,/unavailable::set \(signalStart, startAvailable, blockedStart\)/);
 assert.match(s,/signalStart.setDescription \(startHelp\);\s*signalStart.setTooltip \(startHelp\);/);
});
test('AUTO and planned SIGNAL use one disabled reason, not confirmation action guidance',()=>{
 const s=read('measure/MeasurePlanControlsLayout.h');
 assert.match(s,/unavailable::set \(runAuto, ready, disabledStartReason\)/);
 assert.match(s,/const auto accessibleReason = askBuffer \? bufferHelp : ! ready \? disabledStartReason/);
 assert.match(s,/unavailable::set \(repeatPlan, ready && actionablePlan, disabledPlanReason\)/);
 assert.match(s,/const auto planHelp = askBuffer \? bufferHelp : ! \(ready && actionablePlan\) \? disabledPlanReason/);
 assert.match(s,/button.setTooltip \(actionHelp\)/);
 assert.match(s,/onActionNotice \(actionHelp\)/);
 assert.match(s,/runAuto.setTitle \(askBuffer \|\| ready \? runAuto.getButtonText\(\) : disabledStartReason\)/);
 assert.match(s,/repeatPlan.setTitle \(askBuffer \|\| \(ready && actionablePlan\) \? repeatPlan.getButtonText\(\) : disabledPlanReason\)/);
});
test('footer uses disabled start reason including both lines and omits active shortcut hint',()=>{
 const s=read('PluginEditorHelpLine.cpp');
 assert.match(s,/id == "measure-signal-start" \|\| id == "measure-auto-run" \|\| id == "measure-repeat"/);
 assert.match(s,/unavailable::reasonAt \(under\)/);
 assert.match(s,/reason.replace \("\\n", "  "\)/);
});
test('start-specific compact reasons cover every existing block code and have Japanese catalog translations',()=>{
 const s=read('measure/MeasureLayout.h');
 const compact=s.split('static juce::String compactBlockText')[1].split('static juce::String autoInventoryBlockText')[0];
 const short=s.split('static juce::String startBlockText')[1].split('static juce::String autoInventoryBlockText')[0];
 const full=s.split('static juce::String blockText')[1].split('static constexpr const char* signalPlanNextStep')[0];
 const codes=t=>new Set([...t.matchAll(/"BLOCKED [^"]+"/g)].map(x=>x[0]));
 const c=codes(compact+short);
 for (const x of codes(full)) assert.ok(c.has(x),x);
 const allJa=fs.readdirSync(path.join(root,'juce_shell/src')).filter(n=>/^HyphaJapanese.*\.cpp$/.test(n)).map(read).join('\n');
 for(const t of [compact,short]) for(const [,phrase] of t.matchAll(/return "((?:\\.|[^"\\])*)"/g)){
  assert.ok(phrase.includes('\\n'),phrase);
  assert.ok(allJa.includes('"'+phrase+'"'),phrase);
 }
});
test('disabled status is documented as availability rather than start',()=>{
 const ja=readSplitSource(path.join(root,'docs/manual/measure_stopped.ja.md'),'utf8');
 const en=readSplitSource(path.join(root,'docs/manual/measure_stopped.md'),'utf8');
 assert.match(ja,/灰色の開始ボタンを押しても測定は始まりません/);
 assert.match(en,/Pressing a grey Start control does not start a measurement/);
});
