import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
const y=readFileSync(new URL('../.github/workflows/ci.yml', import.meta.url),'utf8');
test('Windows CTest inventories use case-sensitive equality just as -R does', ()=>{
 for (const name of ['Validate stopped-result product fixtures (Windows)', 'Check isolated REAPER rate and VU delay on Windows', 'Validate Windows APP and measurement release contracts']) {
  const section = y.split(`- name: ${name}`)[1]?.split('\n      - name:')[0];
  assert.ok(section, `missing step: ${name}`);
  assert.match(section, /Where-Object \{ \$_\.name -ceq \$name \}/);
 }
 assert.ok(!y.includes('Where-Object name -EQ $name'));
});
