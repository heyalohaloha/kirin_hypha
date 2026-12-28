import {test} from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';
const read=p=>fs.readFileSync(new URL('../'+p,import.meta.url),'utf8');
test('manual separates VST3-only and AAX scopes in English and Japanese',()=>{
  const doc=read('docs/manual/installation.md'),iss=read('scripts/windows/kirin-hypha-installer.iss');
  assert.match(iss,/#ifdef WithAax\s+PrivilegesRequired=admin\s+#else\s+PrivilegesRequired=lowest\s+PrivilegesRequiredOverridesAllowed=commandline dialog/);
  assert.match(iss,/UsePreviousPrivileges=yes/);
  assert.match(doc,/VST3-only installer supports the current user or all users/);
  assert.match(doc,/VST3 \+ AAX installer requires administrator permission/);
  assert.match(doc,/「このユーザー」または「すべてのユーザー」/);
});

test('the release copy scopes administrator permission to packages containing AAX',()=>{
  const notes=read('docs/release/1.1.60-notes-draft.md').split('Internal review only')[0];
  assert.match(notes,/Windows VST3-only package[^.]*current user or all users/);
  assert.match(notes,/AAX package, where offered,[^.]*administrator permission[^.]*all users/);
  assert.match(notes,/VST3のみ[^。]*このユーザー[^。]*すべてのユーザー/);
  assert.match(notes,/AAXを含む[^。]*管理者権限[^。]*すべてのユーザー/);
});
