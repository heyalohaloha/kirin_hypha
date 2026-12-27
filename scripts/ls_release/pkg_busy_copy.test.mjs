import assert from 'node:assert/strict';
import fs from 'node:fs';
import test from 'node:test';
test('Mac busy-helper notice protects work and gives the retry action',()=>{
  const source=fs.readFileSync(new URL('./pkg_recovery_scripts.mjs',import.meta.url),'utf8');
  assert.match(source,/Save your work, close the DAW and Hypha audio helper, then run the installer again/);
});
