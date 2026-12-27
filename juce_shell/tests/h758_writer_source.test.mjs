import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const read=n=>fs.readFileSync(new URL('../src/'+n,import.meta.url),'utf8');
test('short-lived share and demand production paths defer and retain producer timestamp',()=>{
 const p=read('PluginProcessorDisplayState.cpp');
 assert.match(p,/luSharedZero.publish \(scope, facts, metricChainDemand.currentOwnership \(scope\),\s*juce::Time::currentTimeMillis\(\), true, retiring\)/);
 assert.match(p,/metricSharedZero.publish \(scope, sequenced, juce::Time::currentTimeMillis\(\), retiring, ownership\)/);
 assert.match(p,/metricChainDemand.request \(scope, rate, channels, permitted && metricChainDemand.local\(\),\s*juce::Time::currentTimeMillis\(\), true\)/);
 const s=read('HyphaVuCalibrationFile.h').split('inline ui_write::Receipt publishLeaseText')[1];
 assert.ok(!s.includes('.flush('));
 assert.match(s,/FileOutputStream stream \(temporary.getFile\(\), 0\)/);
 assert.match(s,/getSize\(\).*bytes/);
 assert.match(s,/loadFileAsString\(\) != text \|\| !valid\(\)/);
 assert.match(s,/replaceShortLived \(temporary.getFile\(\), target\)/);
 const replace=read('AtomicFile.h').split('inline bool replaceShortLived')[1].split('\n}\n')[0];
 assert.match(replace,/#if JUCE_WINDOWS[\s\S]*MoveFileExW[\s\S]*1ul\) != 0\) return true;\s*#endif\s*return stage.replaceFileIn \(target\);/);
});
test('1.5s TTL, durable writes and teardown state',()=>{
 const q=read('HyphaUiWriteQueue.h');
 assert.match(q,/1500/);assert.match(q,/job.owner && !job.owner->load/);
 assert.match(q,/std::chrono::seconds\(2\)/);assert.match(q,/worker.join\(\)/);
 assert.match(q,/worker\(\[s=state\]/);
 assert.match(q,/pinModule && pinModule\(\)/);
 const f=read('HyphaVuCalibrationFile.h').split('inline ui_write::Receipt publishLeaseText')[0];
 assert.match(f,/stream->flush\(\)/);
});
test('owner acquisition on worker and generation guard',()=>{
 const c=read('HyphaMetricChainDemand.h');
 assert.match(c,/selected != ownerSelected/);
 assert.match(c,/cancel\(ownerLifetime\)/);
 assert.match(c,/Queue::finished\(ownerPending\)/);
 assert.match(c,/\[file,result\]\(const ui_write::Queue::Guard& valid\)/);
 assert.match(c,/candidate->acquired\(\) \|\| !valid\(\)/);
 assert.match(c,/claim:" \+ token.toStdString\(\)/);
 assert.match(c,/n<63/);
 assert.ok(!c.includes('directory.findChildFiles'));
});
test('durable preferences retain independent keys and old FileLock',()=>{
 const p=read('HyphaUiPreferences.cpp');
 assert.match(p,/FileLock processLock \(file\)/);
 assert.match(p,/batch.swap\(pending->values\)/);
 assert.match(p,/for \(const auto& entry : values\)/);
 assert.match(p,/writeBatch\(file,values\)/);
 assert.match(p,/sessionOverride = !ui_write::Queue::persisted\(pendingWrite\)/);
 assert.match(read('HyphaHoverHelpPreference.cpp'),/sessionOverride = !ui_write::Queue::persisted\(pendingWrite\)/);
 assert.match(read('PluginEditorLanguage.cpp'),/reportPreference\(pendingLanguageWrite/);
 assert.match(read('PluginEditorObservatory.cpp'),/setHybridVuCalibrationDeferred/);
});
test('Appearance shared writer operation owns no Service or editor',()=>{
 const a=read('appearance/AppearanceService.cpp');
 assert.match(a,/\[root, activationValue, choice, acknowledge, result\]/);
 assert.match(a,/Storage writer\(root\)/);
 assert.match(a,/while \(!ui_write::Queue::finished\(receipt\) && !exiting\)/);
 assert.match(a,/if \(exiting\) return/);
 assert.match(a,/writerKey\+":close"/);
});
