import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
const read = name => readFileSync(new URL(name, import.meta.url), 'utf8');

test('user installation guide distinguishes staging and same-scope update from other formats and folders', () => {
  const guide = read('../../docs/manual/installation.md').split('### Windows')[1].split('## Sandbox')[0];
  const setup = read('./kirin-hypha-installer.iss');
  assert.match(guide, /moves aside the older current-user VST3 copy[\s\S]*removes that copy only after successful installation/);
  assert.match(guide, /If Setup is cancelled or fails, it attempts to restore that copy/);
  assert.match(guide, /VST3-only.{0,30}does not update or remove AAX/);
  assert.match(guide, /neither process searches extra DAW scan folders or other users/);
  assert.match(guide, /VST3のみの更新ではAAXを変更しません/);
  assert.match(setup, /#ifdef WithAax[\s\S]*?DestDir: "[^"\n]+Kirin Hypha PRE\.aaxplugin"/);
  assert.match(setup, /CurStep = ssDone[^\n]+HyphaStagePending/);
  assert.match(setup, /restore after unsuccessful install/);
  assert.match(read('./verify-installer.ps1'), /foreach \(\$installPass in 1\.\.2\)/);
});
test('fresh install, reinstall and uninstall must preserve known fixture bytes', () => {
  const scripts = read('verify-installer.ps1').split('# Phase 2:')[0];
  assert.match(scripts, /\$preserved = @\(New-HyphaPreservedSet -PluginScope \$cleanScope -IncludeAax:\$withAax\)/);
  assert.match(scripts, /Assert-HyphaPreservedSet \$preserved "Fresh install pass \$installPass"/);
  assert.match(scripts, /Assert-HyphaPreservedSet \$preserved "Fresh uninstall"/);
  assert.match(scripts, /Remove-HyphaPreservedSet \$preserved/);
  const upgrade=read('installer_upgrade.ps1');
  for (const part of ['ui-preferences.txt','kept take.hypharecord','test source.wav']) assert.ok(upgrade.includes(part));
  const cleanup=upgrade.split('function Remove-HyphaPreservedSet')[1].split('function Install-HyphaPreviousRelease')[0];
  assert.doesNotMatch(cleanup, /-Recurse/);
  assert.match(cleanup, /Get-ChildItem -LiteralPath \$dir -Force\).Count -eq 0/);
});

test('an omitted upgrade matrix reports not run, never passed', () => {
  const result = read('verify-installer.ps1').split('Write-HyphaInstallerQualification $manifestData')[1];
  assert.match(result, /fresh install, repeat install and uninstall verification passed/);
  assert.match(result, /if \(\$null -ne \$upgradeMatrix\) \{\s+Write-Host "[^"]+upgrade verification passed"\s+\} else \{\s+Write-Host "[^"]+upgrade verification not run: previous release installer was not supplied"/);
  assert.doesNotMatch(result, /uninstall and upgrade verification passed/);
});

test('a failed lifecycle neither retries an uninstaller nor destroys the failure sample', () => {
  const fresh=read('verify-installer.ps1').split('# Phase 2:')[0];
  assert.match(fresh, /setup pass=\$installPass exit=\$\(\$process.ExitCode\)/);
  assert.match(fresh, /uninstall exit=\$\(\$uninstall.ExitCode\)/);
  const cleanup=fresh.split('} finally {')[1];
  assert.match(cleanup, /if \(\$freshLifecycleVerified\) \{\s+Remove-HyphaPreservedSet \$preserved/);
  assert.doesNotMatch(cleanup, /Start-Process|Remove-Item/);
  const upgrade=read('installer_upgrade.ps1');
  assert.match(upgrade, /setup scope=\$Scope exit=\$\(\$process.ExitCode\)/);
  assert.match(upgrade, /if \(\$scenarioVerified\) \{\s+Remove-HyphaScenarioState\s+Remove-HyphaPreservedSet/);
  assert.match(upgrade, /missing.Count -gt 0[\s\S]*\$matrixVerified = \$true\s+\}\s+finally \{\s+if \(\$matrixVerified\)/);
});

test('fresh qualification covers both VST3 scopes but does not claim a per-user AAX install', () => {
  const main = read('verify-installer.ps1');
  const writer = read('installer_qualification.ps1');
  assert.ok(main.includes('if ($withAax) { @("all-users") } else { @("current-user", "all-users") }'));
  const block = main.split('foreach ($cleanScope in $expectedFreshScopes) {')[1].split('# Phase 2:')[0];
  assert.ok(block.indexOf('Assert-HyphaInstallerEnvironment') < block.indexOf('Start-Process'));
  assert.ok(block.indexOf('throw "Uninstaller failed') < block.indexOf('$freshScopes += $cleanScope'));
  assert.ok(block.indexOf('Assert-HyphaSignatureRecords $scopeRecords') < block.indexOf('$freshScopes += $cleanScope'));
  assert.ok(main.includes('$upgradeMatrix $freshScopes'));
  assert.ok(writer.indexOf('must cover exactly the installer variant') < writer.indexOf('$manifestData.ci_validation.status = "passed"'));
  assert.ok(writer.includes('-NotePropertyName fresh_lifecycle_scopes -NotePropertyValue @($freshScopes)'));
});
test('VST3 can upgrade the previous per-user install in place without changing elevated-migration preservation', () => {
  const matrix = JSON.parse(read('fixtures/previous-public-installers.json'));
  const scenario = matrix.scenarios.find(s => s.id === 'current-user-1.1.50-to-current-user');
  assert.equal(scenario.new_scope, 'current-user');
  assert.equal(scenario.expect, 'replaced');
  assert.equal(scenario.vst3_only_installer, true);
  const upgrade = read('installer_upgrade.ps1');
  assert.ok(upgrade.includes('if ($scenario.vst3_only_installer -and $withAax) { continue }'));
  assert.ok(upgrade.includes('if (!$withAax) { $required += @('));
  assert.ok(upgrade.includes('$Scenario.new_scope -eq "all-users" -and (Test-Path -LiteralPath $userUninstallDir'));
});


import { win32 } from 'node:path';

test('ordinary non-ASCII path and file durability cases do not assume a Windows directory barrier',()=>{
  const paths=['試験ユーザー','Local','Kirin','保存.wav'];
  const fixture=win32.join('C:\\Users', ...paths);
  assert.equal(win32.basename(fixture),'保存.wav');
  assert.equal(win32.relative('C:\\Users',fixture),paths.join('\\'));
  const durable=read('../../crates/kirin_measure/src/atomic_file_durable.rs');
  assert.match(durable,/Windows: .sync_data. \(FlushFileBuffers\) on the file only/);
  const exchange=read('../../crates/kirin_measure/src/analysis_exchange_windows.rs');
  assert.ok(exchange.includes('CreateFileMappingW('));
  assert.ok(exchange.includes('MapViewOfFile('));
  const cleanup=read('./installer_upgrade.ps1');
  assert.ok(cleanup.includes('-LiteralPath'));
});
