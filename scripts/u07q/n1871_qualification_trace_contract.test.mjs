import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read=p=>readFileSync(new URL('../../'+p,import.meta.url),'utf8');
const cpp=read('juce_shell/src/u07q/Controller.cpp'), clock=read('juce_shell/src/u07q/Clock.h');
const evidence=read('juce_shell/src/u07q/Evidence.cpp'), cmake=read('juce_shell/cmake/U07Q.cmake');
const proc=read('juce_shell/src/PluginProcessor.h'), ffi=read('crates/kirin_hypha_ffi/src/measure_signal_rt_trial.rs');
test('actual observed per-take values follow fixed pin comparison',()=>{
 assert(cpp.indexOf('fixed != text')>=0);
 assert(cpp.indexOf('qualification_trace_version')>cpp.indexOf('fixed != text'));
 for(const field of ['checked_ns','callback_ns','native_render','stopped','position_reported','idle','cadence_elapsed_ns','cadence_samples','cadence_callbacks','cadence_prefetch']) assert(cpp.includes('"'+field+'"'),field);
 assert.match(clock,/if \(observation\) \*observation = \{ when, render \}/);
 assert.doesNotMatch(clock,/facts\.store|inputPresentation\.store|outputPresentation\.store/);
});
test('normal C++ and Rust sources do not include the private qualification trace',()=>{
 assert.match(cmake,/if\(NOT KIRIN_HYPHA_U07Q\)[\s\S]*?return\(\)[\s\S]*?target_sources\(\$\{plugin\} PRIVATE src\/u07q\/Controller\.cpp src\/u07q\/Evidence\.cpp/);
 assert.match(proc,/#if defined \(KIRIN_HYPHA_U07Q\)\s*#include "u07q\/Controller.h"/);
 assert.match(ffi,/#\[cfg\(feature = "u07q"\)\]\s*#\[path = "measure_u07q.rs"\]/);
 assert.match(evidence,/event,tick_ns,render,frames,written,plan,preparation,pair,run,clock,epoch/);
 assert.match(evidence,/receipt\.plan[\s\S]*receipt\.epoch/);
 assert.match(evidence,/receipt_binding/);
 assert.match(evidence,/if \(verdict && api\.qualificationEvidence/);
});
test('pilot evidence is captured only from pre-existing product judgment',()=>{
 const rs=read('crates/kirin_hypha_ffi/src/measure_u07q.rs');
 assert.match(rs,/self\.evidence = QualificationEvidence::default\(\);\s*let take = self.take.take/);
 assert.match(rs,/estimate_pilot_delay\([\s\S]*delay\.lag_samples\.ceil\(\) as usize \+ reference.len\(\) > input.len\(\)[\s\S]*evidence\.lag\.get_mut\(channel\)\? = delay\.lag_samples/);
 assert.match(rs,/evidence\.valid = 1;\s*self\.evidence = evidence/);
 assert.match(read('crates/kirin_hypha_ffi/src/measure_u07q_evidence.rs'),/#\[repr\(C\)\][\s\S]*if s.evidence.valid != 1/);
});
