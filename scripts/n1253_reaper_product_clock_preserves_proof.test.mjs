import {test} from "node:test";
import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
const s=p=>readFileSync(new URL("../juce_shell/"+p,import.meta.url),"utf8");
test("production stopped pair cannot use a stationary playhead instead of matching host intervals",()=>{
 const h=s("src/signal/ProductRenderClock.h");
 const native=h.split("if (! host.clockSource || host.clockSource > 3)")[1];
 // Order, not thread identity: POST needs this PRE to have left, PRE needs the last POST.
 assert.match(h,/opened != begin \+ b\.frames \|\| ! finished \(false, opened\)/);
 assert.match(h,/if \(closed && ! finished \(true, closed\)\) return reject \(Why::unfinished\);/);
 assert.match(s("src/signal/ProductPair.h"),/~Leave\(\) \{ c\.leave \(post\); \} \} leave \{ \*clock, post \};\s+if \(! clock->accept \(post, f\)/);
 // Inside a take an unclosed PRE block is terminal; only the first turn of a carried window
 // passes over the one silent block the last take left open.
 assert.match(h,/if \(opened != closed && ! joining\) return reject \(Why::sequence\);/);
 // 100 ms inside a take; only the first turn of a take that carries the window on may wait longer.
 assert.match(h,/const Word limit = joining \? inFlightGraceNs : 100000000;/);
 assert.match(h,/b\.tick <= last\) return reject[\s\S]*?b\.tick - last >= limit\)[\s\S]*?position != b\.position\) return reject/);
 assert.match(h,/previous\[closing\] && b\.tick - previous\[closing\] >= limit/);
 assert.equal(h.split("inFlightGraceNs").length,2);
 assert.match(h,/bool joining = false\)/);
 assert.match(h,/callbackThread\(\), ! joined\[post\]\.load\(\)\);\s+joined\[post\]\.store \(true\);/);
 assert.match(native,/a != end \|\| \(z && z != begin\)/);
 assert.match(native,/out\.source|f\.source = KIRIN_HYPHA_CLOCK_AUDIO_RENDER_TIMELINE/);
 assert.match(s("tests/ProcessorClockWitnessCases.h"),
   /a 100 ms gap for either role is terminal"\);\s+#include "ProcessorClockWitnessLateMismatchCase\.inc"\s+ProductRenderClock authority/);
 const handover=s("tests/ProcessorClockTakeHandoverCase.inc");
 assert.match(s("tests/ProcessorClockWitnessCases.h"),/#include "ProcessorClockTakeHandoverCase\.inc"/);
 assert.match(handover,/inside the take a 100 ms gap is still terminal/);
 assert.match(handover,/a seek during the hand-over is terminal/);
 assert.match(handover,/a hand-over has its own limit/);
 assert.match(s("tests/ProcessorClockWitnessLateMismatchCase.inc"),/laterMismatch\.push \(true, block \(54, true\), 18\)\.state == State::unknown/);
});
