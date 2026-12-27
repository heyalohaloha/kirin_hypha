import assert from 'node:assert/strict';
import {test} from 'node:test';
import fs from 'node:fs';
test('all-users probe handles both role bundle shapes and not arbitrary names', () => {
  const src=fs.readFileSync(new URL('./kirin-hypha-installer.iss',import.meta.url),'utf8');
  const fn=src.match(/function HyphaAllUsersCopyFound: Boolean;([\s\S]*?)\bend;/)[1];
  const paths=Array.from(fn.matchAll(/(Pre|Post) := ExpandConstant\('\{commoncf\}\\VST3\\([^']+)'\)/g),m=>[m[1],m[2]]);
  assert.deepEqual(paths,[['Pre','Kirin Hypha PRE.vst3'],['Post','Kirin Hypha POST.vst3']]);
  for (const [which,file] of paths) for (const kind of ['FileExists','DirExists']) {
    assert.ok(fn.includes(kind+'('+which+')')); assert.notEqual(file,'Other Vendor.vst3');
  }
  assert.doesNotMatch(fn,/FindFirst|DeleteFile|DelTree/);
});
