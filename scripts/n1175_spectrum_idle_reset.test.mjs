import {test} from "node:test";
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
const f=(p)=>readFileSync(new URL("../"+p,import.meta.url),"utf8");
test("disabled worker still drains but resets analysis at most once until actual input",()=>{
 const source=f("crates/kirin_measure/src/spectrum_runtime_worker.rs");
 const idle=source.slice(source.indexOf("if !self.enabled.load(Ordering::Acquire)"),source.indexOf("let Ok(block) = consumers.blocks.pop() else"));
 assert.match(idle,/drain_consumers\(consumers\)/);
 assert.match(idle,/if std::mem::take\(&mut idle_reset_due\)/);
 assert.match(idle,/wait_timeout\(guard, Duration::from_millis\(250\)\)/);
 const live=source.slice(source.indexOf("let Ok(block) = consumers.blocks.pop() else"));
 assert.match(live,/Some\(command\) = self.analysis_commands.for_generation\(selection.generation\)[\s\S]*?idle_reset_due = true;\n\s+let changed_stream = applied_stream_generation != block.stream_generation/);
});
test("do not reduce shown VU real-time budget in exchange for idle relief",()=>{
 assert.match(f("juce_shell/src/HyphaVuNeedleAnimator.h"),/startTimer \(VuFrameCadence::probeMs\)/);
 assert.match(f("juce_shell/src/EditorPresentationPoll.h"),/return showing \|\| visibleMs >= 80 \? visibleMs : 80/);
 assert.match(f("crates/kirin_measure/src/watch_link/fast_vu.rs"),/bound.then\(\|\| TICK.saturating_sub/);
});
