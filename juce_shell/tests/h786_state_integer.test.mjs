import assert from 'node:assert/strict';
import os from 'node:os';
import path from 'node:path';
import {execFileSync} from 'node:child_process';
import fs from 'node:fs';
import test from 'node:test';
const read=p=>fs.readFileSync(new URL('../src/'+p,import.meta.url),'utf8');
test('saved display integers are parsed as whole bounded decimal tokens before applying existing ranges',()=>{
 const s=read('PluginProcessorState.cpp');
 assert.match(s,/#include "HyphaRestoreInteger.h"/);
 for(const k of ['display_state_version','observatory_target','observatory_time_range','observatory_width','observatory_height','meter_context','scale_mode']){
  assert.ok(s.includes('savedInt ("'+k+'"'));
  assert.ok(!s.includes('getIntAttribute ("'+k+'"'));
 }
 const h=read('HyphaRestoreInteger.h');
 assert.match(h,/if \(c < '0' \|\| c > '9'\) return/);
 assert.match(h,/value > \(limit - digit\) \/ 10/);
 assert.match(h,/numeric_limits<int>::min/);
});
test('nested reference version and display colour reject partial numeric tokens',()=>{
 for(const [p,k] of [['ReferenceComparisonSettings.h','version'],['ReferenceComparisonSettings.h','viewed_slot'],['ReferenceMeasuredTarget.h','version'],['ReferenceVisualPreferences.h','colour']]){
  const s=read('reference_audition/'+p);
  assert.ok(s.includes('savedInteger ('));
  assert.ok(!s.includes('getIntAttribute ("'+k+'"'));
 }
});
test('whole decimal model preserves signed valid range and rejects suffix, overflow and empty tokens',()=>{
 const parse=(s,d)=>{s=s.trim();if(!/^[+-]?[0-9]+$/.test(s))return d;const n=BigInt(s);return n>=-2147483648n&&n<=2147483647n?Number(n):d;};
 for(const [s,n] of [['0',0],['-1',-1],['+4',4],['2147483647',2147483647],['-2147483648',-2147483648],['01',1],[' 2 ',2]])assert.equal(parse(s,99),n);
 for(const s of ['','1junk','3.0','2e1','+','2147483648','-2147483649','99999999999999999999999'])assert.equal(parse(s,99),99);
 assert.equal(parseInt('1junk',10),1); // previous partial parser counterexample
});

test('the shipped C++ parser keeps widths and heights written with spaces or a leading plus', {skip: process.platform === 'win32'}, () => {
 const dir=fs.mkdtempSync(path.join(os.tmpdir(),'h786-'));
 try {
  const header=new URL('../src/HyphaRestoreInteger.h',import.meta.url).pathname;
  const source=path.join(dir,'h786.cpp'), bin=path.join(dir,'h786');
  fs.writeFileSync(source,`#include "${header}"
#include <cstdio>
int main() {
 using hypha::state_restore::savedInteger;
 for (const char* s : { "900", " 900", "900 ", "+900", " +600\\n", "\\t300\\r\\n", "900px", "" })
  std::printf ("%d\\n", savedInteger (s).value_or (-1));
}
`);
  execFileSync('c++',['-std=c++17','-o',bin,source]);
  assert.deepEqual(execFileSync(bin).toString().trim().split('\n').map(Number),[900,900,900,900,600,300,-1,-1]);
 } finally { fs.rmSync(dir,{recursive:true,force:true}); }
});
