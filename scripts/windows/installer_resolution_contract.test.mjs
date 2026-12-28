import assert from 'node:assert/strict';
import fs from 'node:fs';
import test from 'node:test';
test('unreadable plugin-search roots never prove absence of a second bundle', () => {
  const src = fs.readFileSync(new URL('./installer_upgrade.ps1', import.meta.url), 'utf8');
  const fn = src.split('function Get-HyphaPluginResolution {')[1].split('function Get-HyphaPayloadHashes')[0];
  assert.match(fn, /Get-ChildItem[^\n]+-ErrorAction Stop/);
  assert.match(fn, /catch\s*\{\s*throw /);
  assert.doesNotMatch(fn, /SilentlyContinue/);
});

test('locked refusal checks additions, removals, renames, casing and original bytes', () => {
  const src = fs.readFileSync(new URL('./installer_upgrade.ps1', import.meta.url), 'utf8');
  const section = src.slice(src.indexOf('$olderCopy ='), src.indexOf('refused (older current-user copy left intact)'));
  assert.match(section, /\$olderCopy = @\(Get-HyphaPriorVst3Inventory \$userVst3\)/);
  assert.match(section, /\$afterCopy = @\(Get-HyphaPriorVst3Inventory \$userVst3\)/);
  assert.match(section, /Compare-Object -CaseSensitive -ReferenceObject @\(\$olderCopy.file\) -DifferenceObject @\(\$afterCopy.file\)/);
  assert.match(section, /Assert-HyphaPreservedSet \$olderCopy/);
  const snapshot = src.split('function Get-HyphaPriorVst3Inventory')[1].split('function Invoke-HyphaUpgradeScenario')[0];
  assert.match(snapshot, /foreach \(\$role in @\("PRE", "POST"\)\)/);
  assert.match(snapshot, /Get-ChildItem -LiteralPath \$bundle -Recurse -Force -File -ErrorAction Stop/);
});
