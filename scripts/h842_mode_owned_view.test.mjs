import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
const root=process.cwd(), baseline=process.env.H842_BASELINE;
const read=p=>fs.readFileSync(baseline&&fs.existsSync(path.join(baseline,p))?path.join(baseline,p):path.join(root,p),'utf8');
const prefix='juce_shell/src/';
test('accepted request supplies explicit stage owner and read projects only copies',()=>{
 const p=read(prefix+'signal/ProductLogicAutoPressController.h'),s=read(prefix+'signal/ProductSignalTypes.h');
 assert.match(p,/result.signalOwnedStage = ! request.automatic/);
 assert.match(p,/copyForView \(automatic, signal\)[^]+scopeResultView \(measureModePreference\(\), autoResultContextCurrent \(true\), automatic, signal\)/);
 assert.match(s,/mode == 0u && a.signalOwnedStage && ! currentAuto[^]+a = \{\};[^]+a.hiddenForeignResult = true/);
 assert.match(s,/mode == 1u[^]+a = \{\}/);
 assert.match(s,/a.hiddenForeignBusy = busy/);
 assert.match(s,/mode == 2u && currentAuto && signal.takeGeneration == 0[^]+a.stage = measure_face::SessionStage::idle[^]+a.measured = a.decided = a.extra = 0[^]+a.fileToken = 0/);
});
test('tab transition clears stale display before poll, then polls even same revision; save has original mode gate',()=>{
 const p=read(prefix+'HyphaObservatoryMeasure.h'),v=read(prefix+'measure/MeasureActions.h');
 assert.match(p,/void adoptMeasureMode[^]+measurement.automatic = \{\}[^]+productSnapshotViewMode = 255u[^]+displayedMeasureMode = mode[^]+setMeasureFilePresentation \(0\)/);
 assert.match(v,/return state.hiddenForeignBusy \|\| \(measurement.active\(\)/);
 assert.match(v,/automatic.revision = productSnapshotViewMode == displayedMeasureMode[^]+UINT64_MAX/);
 assert.match(p,/measureFileBoundMode == displayedMeasureMode/);
 const f=read(prefix+'PluginProcessorService.cpp');
 assert.match(f,/mode == 0u && \(! autoResultContextCurrent \(true\)[^]+kirin_hypha_auto_matches/);
 assert.match(f,/mode == 2u && \(! productSnapshot.signal.standaloneReceipt/);
});
test('hidden foreign status cannot bypass native ready or deliberate press',()=>{
 const s=read(prefix+'measure/MeasurePlanControlsLayout.h');
 assert.match(s,/freshHiddenAuto = autoPresented\(\) && saved.hiddenForeignResult/);
 assert.match(s,/eligible = nextBlock.isEmpty\(\) && signalReady[^]+freshHiddenAuto[^]+signalGeneration != 0[^]+! measureBusy\(\) && ! measureDisclosureBlocked/);
 assert.match(s,/asking = measure_face::asksAfterQuiet \(measure_face::stepWords \(status\)\)/);
 assert.match(s,/asking \? "Start measurement" : u8"Check −60 dBFS"/);
});
