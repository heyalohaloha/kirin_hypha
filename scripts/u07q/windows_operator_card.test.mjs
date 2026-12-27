import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {windowsScope} from './windows_receipt_review.mjs';

const load = f=>readFileSync(new URL('../../docs/manual/u07q/'+f,import.meta.url),'utf8');
const card = load('u07q-win-five-host-operator-card.ja.md');
const collector = load('u07q-win-plan.ps1');
const reviewer = load('u07q-win-review.ps1');
const section = collector.slice(collector.indexOf('$Evidence = Canonical'));
const nativeHost = Object.fromEntries(Array.from(section.matchAll(
  /^    "([A-Za-z]+)" \{ '([^']+)' \}/gm), ([,k,v])=>[k,new RegExp(v,'i')]));

test('exactly five host rows with separate AAX receipt, standard paths are reference only',()=>{
  for(const [host,,wrapper] of windowsScope) assert.ok(card.includes('| '+host+' | '+wrapper+' '),host);
  assert.equal(card.match(/\| .*? \| VST3 /g).length,4);
  assert.match(card,/Pro Tools.*AAX.*対象外/);
  assert.match(card,/通常の検索先（書き込み先ではない）/);
  assert.doesNotMatch(collector,/ProgramFiles|Audio\\Plug-Ins|Start-Process|Install-Plugin/);
});
test('using actual draft PS literals, instances from different fictional host rows do not bind',()=>{
  const samples={
    REAPER:['REAPER','reaper64'], Cubase:['Cubase','Cubase14.0.10','Cubase 15'],
    Sonar:['Sonar','Cakewalk','Cakewalk Sonar'], StudioPro:['Studio Pro','Studio One'],
  };
  for(const [family,exes] of Object.entries(samples)) for(const candidate of exes)
    for(const declared of Object.keys(nativeHost)) assert.equal(nativeHost[declared].test(candidate),declared===family);
  assert.equal(Object.keys(nativeHost).length,4);
  for(const expr of Object.values(nativeHost))
    for (const bad of ['C:\\Program Files\\Cubase','Pro Tools','Sonar.exe','Unknown']) assert.ok(!expr.test(bad));
});
test('PS Collect boundaries are before the copy; all five digest checks are required separately',()=>{
  const stop=section.indexOf('Copy-Item');
  assert.ok(stop>0);
  for(const field of ['commit','source','trial','pre','post','tap_a','tap_b']) {
    assert.ok(section.indexOf('$Report.'+field)>=0 && section.indexOf('$Report.'+field)<stop,field);
  }
  assert.match(section.slice(0,stop),/\$UUID -cnotmatch '\^\[0-9a-f\]\{32\}\$' -or \$Report\.trial -cne \$UUID/);
  assert.match(section.slice(0,stop),/\$Endpoint\.wrapper -ne 2/);
  assert.match(section.slice(stop),/Copied evidence\.json differs/);
  assert.match(section.slice(stop),/"A\.f32","B\.f32","M\.f32","callbacks\.csv"/);
});
test('receipt types are not approval: read-only N837 entry still independent of fresh staging',()=>{
  assert.match(card,/Collectは承認ではない/);
  assert.match(card,/実コールバック長/);
  assert.match(reviewer,/reviewer commit/);
  assert.doesNotMatch(reviewer,/\bCopy-Item\b|\bSet-Content\b|\bStart-Process\b/);
});
