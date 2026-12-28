import {test} from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
const read=p=>fs.readFileSync(new URL("../crates/kirin_hypha_ffi/src/"+p,import.meta.url),"utf8");
test("completed PRE clears the relay before POST exports exact clear evidence",()=>{
 const src=read("measure_signal_rt_post.rs");
 const drain=src.split("if pre_stop != 0")[1].split("if !command.begun")[0];
 assert.match(drain,/record_post\(command\.binding, None\)/);
 assert.match(drain,/observe_native_muted_callback[\s\S]*?PostBlockReport::observed\(receipt, captured, observed_clear\)/);
 assert.doesNotMatch(drain,/receipt\.ready =|record_post\(.+receipt\.ready/);
 const report=read("measure_signal_post_block_report.rs");
 assert.match(report,/receipt\.confirms_cleared_callback\(route, rate, at\)/);
 assert.doesNotMatch(report,/PostMuteProof|pub\(in super::super\)\s+ready/);
 assert.match(read("measure_signal_rt_ffi.rs"),/if report\.confirmed_clear\s*\{\s*CONFIRMED_CLEAR\s*\}/);
});
