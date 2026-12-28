import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
const root=process.env.H762_SOURCE || path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const read=n=>fs.readFileSync(path.join(root,'juce_shell/src',n),'utf8');
test('chooser has one current next action and preserves condition and stopping safety',()=>{
 const h=read('measure/DeviceBufferPrompt.h');
 const helper=h.split('inline juce::String chooseDeviceBufferHelp')[1];
 assert.equal((helper.match(/chooseDeviceBufferReason \(code\)/g)||[]).length,1);
 assert.match(helper,/chooseDeviceBufferFact \(code\)/);
 assert.match(helper,/Keep playback stopped/);
 assert.match(helper,/Close the window and leave playback stopped/);
 assert.doesNotMatch(helper,/blockText/);
 const facts=h.split('inline const char\* chooseDeviceBufferFact')[1].split('template<class Translate>')[0];
 for(const known of ['PRE/POST pair are unverified','Stopped blocks received','not the device buffer','If Audio Mixdown is open, close it','That setting alone does not confirm the processing size','Not Dropout Protection'])
  assert.ok(facts.includes(known),known);
});
test('AUTO, REMEASURE, SIGNAL are the same chooser action before any conflicting resume/confirmation',()=>{
 const layout=read('measure/MeasurePlanControlsLayout.h'),start=read('HyphaObservatoryMeasure.h');
 assert.match(layout,/bufferHelp = measure_face::chooseDeviceBufferHelp/);
 assert.match(layout,/const bool confirm = !askBuffer && eligible/);
 assert.match(layout,/runAuto.setButtonText \(askBuffer \? bufferLabel/);
 assert.match(layout,/repeatPlan.setButtonText \(askBuffer \? bufferLabel/);
 assert.match(layout,/const auto accessibleReason = askBuffer \? bufferHelp/);
 assert.match(layout,/runAuto.setDescription \(accessibleReason\);\s*runAuto.setTooltip \(accessibleReason\);/);
 assert.match(layout,/const auto planHelp = askBuffer \? bufferHelp/);
 assert.match(layout,/repeatPlan.setDescription \(planHelp\);\s*repeatPlan.setTooltip \(planHelp\);/);
 assert.match(start,/const auto startHelp = askBuffer \? measure_face::chooseDeviceBufferHelp/);
 assert.match(start,/signalStart.setDescription \(startHelp\);\s*signalStart.setTooltip \(startHelp\);/);
 assert.doesNotMatch(start,/chooseDeviceBufferReason \(measureCopyCode \(measureBlockCode\(\)\)\)\) \+ "\\n" \+ why/);
});
test('every fact/chooser wording has an exact Japanese entry, without new action phrases',()=>{
 const h=read('measure/DeviceBufferPrompt.h');
 const ja=read('HyphaJapaneseMeasureStops.cpp');
 const obs=read('HyphaJapaneseObservatory.cpp');
 for(const section of [h.split('inline const char* chooseDeviceBufferReason')[1].split('inline const char* chooseDeviceBufferFact')[0],
                        h.split('inline const char* chooseDeviceBufferFact')[1].split('template<class Translate>')[0]])
  for(const [,phrase] of section.matchAll(/return "((?:\\.|[^"\\])*)"/g)) assert.ok(ja.includes('"' + phrase + '"'),phrase);
 assert.match(obs,/"Keep playback stopped", u8"/);
 assert.match(ja,/"Close the window and leave playback stopped\.", u8"/);
});
