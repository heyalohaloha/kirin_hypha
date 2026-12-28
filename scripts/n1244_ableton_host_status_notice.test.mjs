import {test} from "node:test";
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
const read=p=>readFileSync(new URL("../"+p,import.meta.url),"utf8");
test("Ableton Live: ordinary notices do not claim that stopped Start or APP is proven",()=>{
 const en=read("docs/manual/ableton_measurement_status.md"), ja=read("docs/manual/ableton_measurement_status.ja.md");
 for(const token of ["AUTO","SIGNAL","SOUND","APP","PRE","POST","Kirin OS"]) {
   assert.ok(en.includes(token),token);
   assert.ok(ja.includes(token),token);
 }
 assert.match(en,/do not establish that Live can start stopped measurement/);
 assert.match(ja,/開始できると確認した専用手順ではありません/);
 assert.ok(read("docs/manual/measure_stopped.md").includes("(ableton_measurement_status.md)"));
 assert.ok(read("docs/manual/measure_stopped.ja.md").includes("(ableton_measurement_status.ja.md)"));
 const compiled=read("crates/kirin_measure/src/measure_probe_qualification.rs");
 const row=compiled.split("const APPROVED_FAMILIES:")[1].split("pub fn family_row_open")[0];
 assert.match(row,/family: HostFamily::LogicPro/);
 const confirm=read("juce_shell/src/signal/ProductConfirmedBufferController.h");
 assert.match(confirm,/&& kirin_hypha_product_family_open_v1/);
});
