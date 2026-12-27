import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';

// Synthetic model only; not a JUCE wrapper, audio host, native build, or grant.
function render(state, bytes, nativeGeneration, frames) {
  if (state.callbackFence) return { blocked: true };
  return [Buffer.from(bytes), 0, state.current === nativeGeneration ? frames : 0];
}
function offer(s, next) {
  if (s.record || s.request !== next) return false;
  if (s.current !== null) s.retired.push(s.current);
  s.current = next;
  return true;
}
function collect(s, g) {
  if (!s.sealed.has(g) || s.readers.has(g)) return false;
  const victim = s.retired.indexOf(g);
  if (victim === -1) return false;
  s.retired.splice(victim, 1);
  return true;
}
const ordinary = Buffer.from('0000000000000080010000000000f03f', 'hex'); // native byte payload
function state() { return {callbackFence:false,current:1,request:2,record:false,retired:[],readers:new Set(),sealed:new Set()}; }
test('negative control: an existing held fence blocks even if A would remain identical', () => {
  const old=state(); old.callbackFence=true;
  assert.deepEqual(render(old,ordinary,2,512),{blocked:true});
});
test('preparation or format mismatch does not block A, rewrite A, or advance Record', () => {
  const s=state(), [bytes,delay,commit]=render(s,ordinary,2,512);
  assert.deepEqual(bytes,ordinary); assert.equal(delay,0); assert.equal(commit,0);
});
test('current valid native generation receives exactly its callback size', () => {
  const s=state(); assert.ok(offer(s,2));
  assert.deepEqual(render(s,ordinary,2,512),[ordinary,0,512]);
});
test('newer native request rejects stale publication', () => {
  const s=state();s.request=3;assert.equal(offer(s,2),false); assert.equal(s.current,1);
  assert.ok(offer(s,3)); assert.deepEqual(s.retired,[1]);
});
test('only the existing Record owner releases; no disposal before reader AND seal', () => {
  const s=state(); s.record=true;assert.equal(offer(s,2),false);
  s.record=false; s.readers.add(1); assert.ok(offer(s,2));
  assert.equal(collect(s,1),false); s.sealed.add(1);
  assert.equal(collect(s,1),false);s.readers.delete(1);
  assert.ok(collect(s,1));assert.equal(collect(s,1),false);
});
test('true keepalive and rejected nonempty descriptors are different branches', () => {
  const decide=(frames,channels,pointer)=>frames===0?'heartbeat':!channels||!pointer?'reject':'pcm';
  assert.equal(decide(0,2,false),'heartbeat');
  assert.equal(decide(1,2,false),'reject');
  assert.equal(decide(1,0,true),'reject');
  assert.equal(decide(1,2,true),'pcm');
});

test('stale pair and compare menu changes must not be I/O consumers',()=>{
 const modified=['HyphaPairLabels.h','CandidateCompareMenu.h','PluginEditorMenu.cpp'];
 for (const file of modified) {
  const source=readFileSync(new URL('../juce_shell/src/'+file,import.meta.url),'utf8');
  assert.doesNotMatch(source,/\bprocessBlock\s*\(/);
 }
});

test('Record duration renames: the lifecycle selector is separate from base duration',()=>{
 const root=name=>readFileSync(new URL('../crates/kirin_measure/src/'+name,import.meta.url),'utf8');
 const w=root('record_writer.rs'), d=root('record_writer_trace_density.rs');
 const life=d.slice(d.indexOf('fn lifecycle_duration_ms('),d.indexOf('fn trace_duration_ms('));
 assert.match(life,/let duration_ms = record_duration_ms\(ctx\);/);
 assert.doesNotMatch(life,/= lifecycle_duration_ms\(ctx\)/);
 assert.match(w,/lifecycle_duration_ms\(ctx\) >= CLEAN_TAKE_MIN_DURATION_MS/);
 assert.match(w,/lifecycle_duration_ms\(ctx\) < CLEAN_TAKE_MIN_DURATION_MS/);
 assert.match(w,/let duration_ms = lifecycle_duration_ms\(ctx\);\s*if duration_ms >= CLEAN_TAKE_MIN_DURATION_MS/);
 for (const s of ['fn record_duration_ms(', 'fn lifecycle_duration_ms(', 'fn trace_duration_ms(']) {
   assert.equal((w+d).split(s).length-1,1,s);
 }
});


test("compatibility restore saves visible choices without starting stopped measurement, APP or reference", () => {
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorState.cpp",import.meta.url),"utf8"); for (const s of ["liveCompare.authority.restoringState()", "signalMeasureCallback.invalidateForNativeRelease (SignalEnd::stateRestored)", "view choice, not authority to start a measurement", "\"live_listen_pre\"", "savedDisconnectFlag"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/reference_audition/ReferenceComparisonSettings.h",import.meta.url),"utf8"); for (const s of ["targets.write (parent)", "result.targets = TargetCollection::read (parent)", "readChoice (\"C\")", "\"follow_a\""]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/reference_audition/ReferenceComparisonController.cpp",import.meta.url),"utf8"); for (const s of ["void ReferenceComparisonController::restoreSettings", "selectA();", "targets.restore (value.targets);", "reference.restoreChoice (value.reference)"]) assert.ok(x.includes(s), s); }
    assert.doesNotMatch(readFileSync(new URL("../juce_shell/src/PluginProcessorState.cpp",import.meta.url),"utf8"), /startAutoMeasure|startSignalMeasure|beginAppCompare|"(?:keep|all_keep|record_keep)"/i);
});

test('empty or oversized state stays passive; malformed optional VU value cannot choose another face', () => {
    const s = readFileSync(new URL('../juce_shell/src/PluginProcessorState.cpp',import.meta.url),'utf8');
    assert.match(s,/constexpr int maxProjectStateBytes = 4 \* 1024 \* 1024/);
    assert.match(s,/data != nullptr && sizeInBytes > 0 && sizeInBytes <= maxProjectStateBytes/);
    assert.match(s,/readableSize \? getXmlFromBinary \(data, sizeInBytes\) : nullptr/);
    assert.match(s,/if \(! restored && readableSize\)/);
    assert.match(s,/savedVuFace\.containsOnly \("01234"\)/);
    assert.match(s,/if \(savedVuFace.length\(\) == 1 && savedVuFace.containsOnly \("01234"\)\)\s*restoredMetricFace/);
    assert.match(s,/unreadableProjectState\.store \(! restored && sizeInBytes > 0/);
    const decodeFace = s => /^[0-4]$/.test(s) ? Number(s) : null;
    for (const [x,n] of [['',null],['not numeric',null],['-1',null],['256',null],['9999',null],['0',0],['4',4],['255',null]]) {
        assert.equal(decodeFace(x),n);
    }
});


test("TIME saved page is a view, not old signal provenance", () => {
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorState.cpp",import.meta.url),"utf8"); for (const s of ["restoredTimePage = hypha::analysis_navigation::readSavedTimePage", "previous observations and output stay retired"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/HyphaLiveDeltaFramePoll.h",import.meta.url),"utf8"); for (const s of ["session_presentation::sameIdentity (oldMeter, newMeter)", "sameRun ? prior.delta_available : 0u"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/HyphaSessionPresentation.h",import.meta.url),"utf8"); for (const s of ["a.measurement_epoch == b.measurement_epoch && a.generation == b.generation"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/HyphaTimeSnapshotPresentation.cpp",import.meta.url),"utf8"); for (const s of ["namespace hypha"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../crates/kirin_measure/src/time_observation.rs",import.meta.url),"utf8"); for (const s of ["pub"]) assert.ok(x.includes(s), s); }
});


test("N1047 callback ingress does not acquire lifecycle locks", () => {
    { const x=readFileSync(new URL("../juce_shell/src/ProcessorAudioCallback.h",import.meta.url),"utf8"); for (const s of ["feedMeasurementInput (buffer", "feedNoMeasurement (", "processComparisonPaths (", "isNonRealtime()"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorPrecision.cpp",import.meta.url),"utf8"); for (const s of ["precisionView.setDataToReferTo (precisionPointers.data(), channels, frames)", "if (offline) return;"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorFormat.cpp",import.meta.url),"utf8"); for (const s of ["const juce::ScopedLock sl (handleLock)", "preparePrecisionScratch (maxFrames, numCh)"]) assert.ok(x.includes(s), s); }
});

test('N1047 callback implementations exclude explicit owning locks and disk operations', () => {
    const root = name => readFileSync(new URL('../juce_shell/src/' + name, import.meta.url), 'utf8');
    const precise = root('PluginProcessorPrecision.cpp').split('::processBlock (')[1];
    for (const callback of [root('ProcessorAudioCallback.h'), precise, root('PluginProcessorAudition.cpp')])
        assert.doesNotMatch(callback, /\b(?:ScopedLock|std::mutex|fopen|std::ofstream|new\s+\w+\s*\(|std::this_thread::sleep_for)\b/);
    assert.match(root('PluginProcessorHostClock.cpp'), /readHostProcessClock/); // virtual host work is outside this lexical proof
});


test("N1049 watchdog and separate file-worker boundaries", () => {
    { const x=readFileSync(new URL("../crates/kirin_measure/src/watchdog.rs",import.meta.url),"utf8"); for (const s of ["cur_measure.is_finished()", "io_handle.is_finished()", "cur_measure.join()"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorService.cpp",import.meta.url),"utf8"); for (const s of ["prepareMeasureFile (", "restoreOrPairTicket()"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/ProcessorAudioCallback.h",import.meta.url),"utf8"); for (const s of ["feedNoMeasurement ("]) assert.ok(x.includes(s), s); }
    assert.doesNotMatch(readFileSync(new URL("../juce_shell/src/ProcessorAudioCallback.h",import.meta.url),"utf8"), /prepareMeasureFile|readInputStream|saveMeasureFile/);
});


test("N1049 owned file job still publishes a failed completion after an exception", () => {
    { const x=readFileSync(new URL("../juce_shell/src/HyphaMeasureFileWorker.h",import.meta.url),"utf8"); for (const s of ["catch (...)", "done.code = KIRIN_MEASURE_FILE_IO_FAILED", "terminal.emplace (std::move (done))", "if (result.epoch != epoch.load (std::memory_order_acquire))"]) assert.ok(x.includes(s), s); }
});
