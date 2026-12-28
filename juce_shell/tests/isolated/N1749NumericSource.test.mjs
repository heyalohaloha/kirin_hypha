import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const src=p=>readFileSync('crates/kirin_measure/src/'+p,'utf8');
test('three-take reducer suppresses invalid pre and nonfinite spread',()=>{
 const c=src('measure_analysis/low_takes.rs');
 assert.match(c,/a\.iter\(\)\.chain\(\*b\)\.all\(\|v\| v\.is_finite\(\)\)/);
 assert.match(c,/!spread\.is_finite\(\)[\s\S]*?NotMeasured/);
});
test('f32 plateau accumulates in f64 before rounding once',()=>{
 const c=src('measure_analysis/low_takes.rs');
 assert.match(c,/tail\.iter\(\)\.copied\(\)\.map\(f64::from\)\.sum::<f64>\(\)/);
 assert.match(c,/f64::from\(\*v\) \/ mean/);
});
test('energy decay suppresses unrepresentable ratio and nonfinite fit',()=>{
 const c=src('measure_offline/decay.rs');
 assert.match(c,/let ratio = \(sum \/ p\)\.min\(1\.0\);[\s\S]*?ratio > 0\.0/);
 assert.match(c,/!xx\.is_finite\(\) \|\| !yy\.is_finite\(\) \|\| !xy\.is_finite\(\)/);
});
