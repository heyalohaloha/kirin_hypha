import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
const read=path=>readFileSync(new URL('../../../'+path,import.meta.url),'utf8');
test('Standalone tone uses its actual Rust value; grid remains separate',()=>{
 const rust=read('crates/kirin_hypha_ffi/src/measure_product_controls.rs');
 assert.match(rust,/Repeatability::BelowFloor => \{\s*out.value =/);
 assert.match(read('juce_shell/src/signal/ProductToneGroup.h'),/floorText \(limit_reading::toneBound \(v.value, v.levels\[0\]\[0\]\)\)/);
 assert.match(read('juce_shell/src/signal/ProductAutoMetricLabels.h'),/floorText \(t\[0\]\)/);
});
test('THD+N limit does not produce a point or a trend; temporal reasons remain separate',()=>{
 const rows=read('juce_shell/src/signal/ProductAutoRows.h');
 assert.match(rows,/if \(limit_reading::isBound \(p.qualifier\)\) \{\s*out.rows\[3\].origin = \{\}; out.rows\[3\].trend.clear\(\);\s*out.rows\[3\].reading = toneLabel \(p\); out.rows\[3\].state = "BELOW FLOOR";\s*break;/);
 assert.match(rows,/if \(p.qualifier >= 5 && p.qualifier <= 9\) \{\s*out.rows\[3\].origin = \{\}; out.rows\[3\].reading = \(p.qualifier == 5 \|\| p.qualifier == 9\) \? toneLabel\(p\) : juce::String\(\);/);
 assert.match(rows,/if \(p.qualifier != 1\) point.coherent = false/);
});
