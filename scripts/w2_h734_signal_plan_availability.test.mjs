import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const read=p=>fs.readFileSync('juce_shell/src/'+p,'utf8');
test('controls and action menu use the same available choice math',()=>{
 const action=read('measure/MeasureActions.h'), layout=read('measure/MeasurePlanControlsLayout.h');
 assert.match(action,/measure_plan_edit::allowsHz/);
 assert.match(action,/measure_plan_edit::frequencies/);
 assert.match(layout,/measure_plan_edit::frequencyChoices/);
 assert.match(layout,/measure_plan_edit::waveChoices/);
 assert.match(layout,/unavailable::set \(\*b, hypha::measure_plan_edit::editOffered/);
});
test('empty/raced menu provides reason without starting or editing a plan',()=>{
 const action=read('measure/MeasureActions.h'), dict=read('HyphaJapaneseMeasureStops.cpp');
 const body=action.slice(action.indexOf('if (menu.getNumItems()'),action.indexOf('auto* anchor = field'));
 assert.match(body,/onActionNotice/);
 assert.match(body,/No other frequency in this plan/);
 assert.match(body,/No other waveform in this plan/);
 assert.match(body,/return;/);
 assert.doesNotMatch(body,/updateSelectedPlan|requestProductStart|onPlanChange/);
 assert.match(dict,/No other frequency in this plan/); assert.match(dict,/No other waveform in this plan/);
});
