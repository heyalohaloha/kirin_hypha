import test from 'node:test'; import assert from 'node:assert/strict'; import fs from 'node:fs';
const base='crates/kirin_measure/src/';
const read = p=>fs.readFileSync(base+p,'utf8');
const encode=()=>read('measure_auto_file_encode.rs');
const helpers=()=>read('measure_auto_file_encoding_helpers.rs');
test('new header preserves 24 existing names and appends reason before independently added channel',()=>{
 const s=encode();
 assert.match(s, /identity,ordinal,plan,frequency_hz,level_cdbfs,take,receipt,gain_db,state,metric,unit,",\s*"value,spread,basis,curve,x,pre,post,delta,low,high,x_unit,delta_unit,row_hz,reason\\r\\n/);
 assert.match(s,/channels::append_channels\(&csv,\s*s,\s*curves\)/);
 assert.match(read('measure_auto_file_channels.rs'),/fields\.first\(\)\.map\(String::as_str\)\s*==\s*Some\("identity"\)\s*\{\s*return "channel";/);
});
test('unavailable reason is sourced from same snapshot map and absent stays empty',()=>{
 const s=encode();
 assert.match(s,/write_csv_reason\s*\(\s*&mut csv,\s*s\.unavailable\s*\.get\s*\(&k\)\s*\.map\s*\(String::as_str\)\s*\.unwrap_or_default\(\),?\s*\)\?;/);
 assert.match(s,/let Some\(o\) = s\.completed\.get\(&k\) else/);
 assert.match(s,/Sha256::digest\s*\(&json\)/);
});
test('exact fields for all fixed writer branches including moving and end',()=>{
 const s=encode(), c=read('measure_auto_file_cursor.rs'), e=read('measure_auto_file_end.rs');
 const fixed=[...s.matchAll(/"([^"\n]*(?:control,resumed_runs|control,\{\},s,|,raw|,verified_digital_zero,|\{id\},\{gain\},|,plot,|\{\},\{\},\{\},\{\},\{\},\{\},,,,,\{\},)[^"\n]*\\r\\n)"/g)].map(x=>x[1]);
 assert.ok(fixed.length>=6);
 assert.ok(fixed.every(x=>x.endsWith(',\\r\\n')));
 assert.match(e, /end_widest_callback,ms,\{ms\},+\\r\\n/);
 assert.match(c,/write_csv_reason \(csv, reason\)\?;/);
});
test('comma, quote and newline encoded rather than corrupting the CSV record',()=>{
 const s=helpers();
 assert.match(s,/fn write_csv_reason/);
 // Which characters are quoted, and that every row keeps 26 columns, is run in measure_auto_file_csv_tests.rs.
 assert.match(s,/fn text\(value: &str\)/);
 assert.match(s,/value\.contains\(\[',', '"', '\\r', '\\n'\]\)/);
 assert.match(s,/value\.replace\('"', "\\"\\""\)/);
 assert.match(s,/csv\.push_str\(&text\(reason\)\)/);
 assert.match(s,/csv\.push_str\("\\r\\n"\)/);
});
