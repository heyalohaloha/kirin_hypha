import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
const ci = readFileSync(new URL('../.github/workflows/ci.yml', import.meta.url), 'utf8');
test('Windows requires both isolated CTest registrations and immediate native exit checks', () => {
  const block=ci.split('name: Check isolated REAPER rate and VU delay on Windows')[1]?.split('- name:')[0];
  assert.ok(block);
  for (const name of ['kirin_isolated_reaper_rate','kirin_isolated_vu_delay']) assert.ok(block.includes(name));
  assert.match(block,/shell: pwsh/);
  assert.match(block,/--show-only=json-v1 -R \$pattern\s+if \(\$LASTEXITCODE -ne 0\)/);
  assert.match(block,/\$resolved\.Count -ne 1[\s\S]{0,160}DISABLED/);
  assert.match(block,/--no-tests=error --output-on-failure (?:--output-junit "[^"]+" )?-R \$pattern\s+if \(\$LASTEXITCODE -ne 0\)/);
});
