import assert from 'node:assert/strict';
import fs from 'node:fs';
import { test } from 'node:test';

const read = path => fs.readFileSync(new URL(path,import.meta.url),'utf8');
const iss = read('./windows/kirin-hypha-installer.iss');
function line(language, key) {
  const prefix = language + '.' + key + '=';
  return iss.split('\n').find(text => text.startsWith(prefix))?.slice(prefix.length) || '';
}
test('cancelled or incomplete Windows migration is not guaranteed to have restored anything', ()=> {
  assert.match(line('english','HyphaMigrationReadyMemo'), /tries to restore/);
  assert.match(line('japanese','HyphaMigrationReadyMemo'), /試みます/);
  for (const locale of ['english','japanese']) {
    assert.match(line(locale,'HyphaMigrationFailed'), /Kirin Hypha Setup Recovery/);
    assert.doesNotMatch(line(locale,'HyphaMigrationUnchecked'),/PowerShell/);
  }
});
test('a DAW in use and a preflight refusal have different next actions', ()=> {
  assert.match(line('english','HyphaMigrationInUse'),/Save your work, close the DAW/);
  assert.match(line('japanese','HyphaMigrationInUse'),/作業を保存し、DAW/);
  assert.match(line('english','HyphaMigrationUnchecked'),/keep the setup log and ask this computer’s administrator/i);
  assert.match(line('japanese','HyphaMigrationUnchecked'),/セットアップのログを残し、このパソコンの管理者/);
});
for (const os of ['mac','windows']) {
  test(os+' quick guide has first install, upgrade, missing, blocked, uninstall in both languages', () => {
    const parent = read('../docs/manual/installation.md');
    for (const suffix of ['', '.ja']) {
      const filename = 'installation-'+os+suffix+'.md';
      assert.ok(parent.includes('('+filename+')'));
      const body=read('../docs/manual/'+filename);
      assert.equal(body.match(/^## /gm)?.length,5);
      assert.match(body,/1\.1\.59/);
      assert.match(body,/PRE/); assert.match(body,/POST/);
      assert.match(body,suffix? /プロジェクト/ : /project/i);
      assert.match(body,suffix? /ログ|記録/ : /log|evidence/);
      if (os==='windows') assert.match(body,suffix? /インストールされているアプリ/ : /Installed apps/);
      else assert.match(body,/support\.apple\.com/);
    }
  });
}
