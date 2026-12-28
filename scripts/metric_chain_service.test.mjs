import {readSplitSource} from './h830/read_split_source.mjs';
import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const source = name => readSplitSource(new URL(`../juce_shell/src/${name}`, import.meta.url), 'utf8');

test('Reference zero service belongs to POST processor lifetime, not its editor', () => {
  const constructor = source('PluginProcessor.cpp');
  const constructorBody = constructor.slice(constructor.indexOf('KirinHyphaProcessorBase::KirinHyphaProcessorBase'),
    constructor.indexOf('void KirinHyphaProcessorBase::releaseResources'));
  assert.match(constructorBody, /if \(role == Role::Post\) triggerAsyncUpdate\(\)/);
  assert.doesNotMatch(constructorBody, /\b(?:requestServiceTimer|startTimer)\s*\(/);
  const timer = source('PluginProcessorService.cpp');
  const deferred = timer.slice(timer.indexOf('void KirinHyphaProcessorBase::handleAsyncUpdate()'),
    timer.indexOf('void KirinHyphaProcessorBase::timerCallback()'));
  assert.match(deferred, /startTimer \(50\)/);
  const processorLifecycle = source('PluginProcessorLifecycle.cpp');
  assert.match(processorLifecycle, /cancelPendingUpdate\(\)/);
  assert.match(timer, /serviceReferenceMetrics\(\)/);
  assert.match(timer, /role != Role::Post && !metricChainDemand\.local\(\)/);
  const editor = source('PluginEditorLu.h');
  assert.doesNotMatch(editor, /shareReference|shareMetricZero/);
  const lifecycle = source('PluginEditorLifecycle.cpp');
  assert.match(lifecycle, /setReferenceMetricObservationEnabled \(false\)/);
  const service = source('PluginProcessorDisplayState.cpp');
  assert.match(service, /metricChainDemand\.local \(enabled\)/);
  assert.match(service, /const bool localDemand = metricChainDemand\.local\(\);\s*if\(localDemand\) metricChainDemand\.clearDeferredRequest\(\);\s*const bool wanted = localDemand \|\| metricChainDemand\.deferredRequested\(scope,rate,channels\)/);
  assert.match(service, /setMetricOwnershipLease \(wanted \? ownership : nullptr\);\s*controller->setMetricObservationEnabled \(wanted && ownership != nullptr\);/);
  assert.match(service, /if \(!ownership\) \{ serviceReferenceLu \(nullptr\); return; \}[\s\S]*shareMetricZero \(scope, hypha::metric_needle::referenceZero \(runtime,/);
});

test('PRE requests the shared worker without constructing a second native scan', () => {
  const demand = source('HyphaMetricChainDemand.h');
  assert.match(demand, /vu_calibration::writeAtomicText/);
  const peer=source('HyphaMetricDemandReader.h');
  assert.match(peer, /now-written<1500/);
  assert.match(peer, /fields\[0\]!=juce::String\(k.rate\)/);
  assert.match(peer, /fields\[1\]!=juce::String\(k.channels\)/);
  assert.match(demand,/requestReader.wanted\(\{scope,rate,channels\},now\)/);
  assert.doesNotMatch(demand, /kirin_reference_metrics_create|scanPreparedSource|metrics::Runtime/);
  const owner = source('HyphaMetricChainOwner.h') + source('HyphaMetricChainOwner.cpp');
  assert.match(owner, /LOCK_EX \| LOCK_NB/);
  assert.match(owner, /OPEN_ALWAYS, FILE_FLAG_OPEN_REPARSE_POINT/);
  // Match calls, not prose explaining why a stable lock inode must remain.
  assert.doesNotMatch(owner, /\b(?:deleteFile|unlink|unlinkat|remove|DeleteFile[AW]?)\s*\(/);
  assert.doesNotMatch(owner, /\b(?:Thread::sleep|sleep|usleep|nanosleep|Sleep|SleepEx)\s*\(/);
  assert.match(owner, /parent\.isSymbolicLink\(\)/);
});


test('POST revokes stale values and grants the metric worker a lease only on selected demand', () => {
  const service = source('PluginProcessorDisplayState.cpp');
  const branch = service.split('void KirinHyphaProcessorBase::serviceReferenceMetrics()')[1].split('\n}')[0];
  assert.match(branch, /if \(!metricChainDemand\.currentOwnership \(scope\)\) return;[\s\S]*referenceZero \(\{\}, false, sampleRate, channels, i\), true\);/);
  assert.match(branch, /if \(!controller\)\s*\{\s*metricChainDemand\.clearDeferredRequest\(\);\s*shareLuZero \(\{\}, true\);\s*retirePublishedMetricZeros\(\);[^}]*return;/);
  assert.match(branch, /selected = permitted && selection\.libraryReceived && hypha::lu_needle::zeroRole \(selection\) != nullptr;/);
  const unselected = branch.split('if (!selected)')[1].split('const bool wanted')[0];
  assert.match(unselected, /setMetricObservationEnabled \(false\);\s*controller->setMetricOwnershipLease \(\{\}\);\s*retirePublishedMetricZeros\(\);[\s\S]*if \(lease\)\s*\{\s*shareLuZero [\s\S]*deferredSelectionOwnership \(scope, false, false\);[\s\S]*return;/);
  assert.match(branch, /deferredSelectionOwnership \(scope, selected, true\);\s*controller->setMetricOwnershipLease \(wanted \? ownership : nullptr\);[\s\S]*if \(!ownership\) \{[^}]*return; \}[\s\S]*if \(scope != hybridVuCalibrationScope\(\)\) \{[^}]*return; \}[\s\S]*if \(!wanted\) return;[\s\S]*shareMetricZero \(scope,[^\n]*referenceZero \(runtime,/);
});


test('POST processor shares LU even without demand for the metric worker', () => {
  const editor = source('PluginEditorLu.h');
  const post = editor.split('inline metric_needle::Frame refreshPost')[1].split('inline metric_needle::Frame refreshPre')[0];
  assert.match(post, /view\.lu\(\)\.setFacts \(facts\);[\s\S]*processor\.setReferenceMetricObservationEnabled/);
  assert.doesNotMatch(editor, /shareLuZero/);
  const metrics = source('PluginProcessorDisplayState.cpp').split('void KirinHyphaProcessorBase::serviceReferenceMetrics()')[1].split('\n}')[0];
  assert.match(metrics, /referenceFacts \(runtime, readable, hypha::lu_needle::Window::integrated\);\s*shareLuZero \(facts\);\s*serviceReferenceLu [^;]+;\s*if \(!wanted\) return;/);
});


test('lease publication waits for both worker runtimes to apply the current epoch', () => {
  const control = source('reference_audition/ReferenceRuntimeV2Controller.cpp');
  assert.match(control, /\(changed = !metricOwnershipManaged \|\| metricOwnershipLease != lease\)\) metricOwnershipEpoch.changed\(\)/);
  assert.match(control, /!metricOwnershipLease \|\| !metricOwnershipEpoch.current\(\)/);
  const worker = source('reference_audition/ReferenceRuntimeV2Lifecycle.cpp');
  assert.ok(worker.indexOf('metricOwnershipEpoch.ticket()') < worker.indexOf('metricRuntime->setPublisherLease'));
  assert.ok(worker.indexOf('metricSetRuntime->setPublisherLease') < worker.indexOf('metricOwnershipEpoch.acknowledge'));
});


test('metric writer uses the retained lease scope rather than fetching a new scope', () => {
  const sourceText = source('PluginProcessorDisplayState.cpp');
  const writer = sourceText.slice(sourceText.indexOf('void KirinHyphaProcessorBase::shareMetricZero'),
    sourceText.indexOf('hypha::metric_needle::SharedReferenceZero KirinHyphaProcessorBase::sharedMetricZero'));
  assert.match(writer, /currentOwnership \(scope\);\s*if \(!ownership\) return;[\s\S]*sequenced\.generation = \+\+sharedMetricRevision;\s*metricSharedZero\.publish \(scope, sequenced, juce::Time::currentTimeMillis\(\), retiring, ownership\)/);
  assert.doesNotMatch(writer, /hybridVuCalibrationScope/);
  const demand = source('HyphaMetricChainDemand.h');
  assert.doesNotMatch(demand, /files.size\(\) > 64/);
  assert.match(demand, /n<63 && \*peers!=juce::RangedDirectoryIterator\{\}/);
});
