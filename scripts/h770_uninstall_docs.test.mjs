import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';
const read=n=>fs.readFileSync('docs/manual/'+n,'utf8');
test('Mac removal distinguishes installer payload/helper from data and prior recovery copies',()=>{
 const en=read('installation-mac.md'),ja=read('installation-mac.ja.md');
 for(const s of [en,ja])for(const k of ['HyphaAppHelper.app','Kirin Hypha PRE.component','PRE Kirin Hypha.vst3','Kirin Hypha PRE.vst3','Kirin Hypha POST.vst3','Kirin Hypha PRE.aaxplugin','Legal','installer-previous'])assert.ok(s.includes(k),k);
 assert.match(en,/no standalone Mac uninstaller is included/i);
 assert.match(ja,/専用のMacアンインストーラは含まれていません/);
 assert.match(en,/do not remove the enclosing folders/);
 assert.match(ja,/親フォルダをまとめて削除しない/);
});
test('Mac APP helper stops by ending comparison and quitting host; no claim that hidden UI == ended',()=>{
 assert.match(read('installation-mac.md'),/End the APP comparison[\s\S]*hidden picker does not mean the helper has stopped/);
 assert.match(read('installation-mac.ja.md'),/APP比較を終了[\s\S]*選択画面が非表示でも補助が終了したとは限りません/);
});
test('Windows uninstall scope and same AppId uncertainty not guessed; volume receipt and user files preserved',()=>{
 const en=read('installation-windows.md'),ja=read('installation-windows.ja.md');
 for(const s of [en,ja])assert.ok(s.includes('app-direct-mute.json'));
 assert.match(en,/same installer identity[\s\S]*does not identify every format/);
 assert.match(ja,/同じインストーラ識別子[\s\S]*形式を確定できません/);
 assert.match(en,/Do not delete the volume recovery receipt/);
 assert.match(ja,/音量復旧の控えを削除しない/);
});
test('open-DAW uninstall and reinstall preserve settings/results, 1.1.59 legacy scope not inferred',()=>{
 for(const p of ['installation-mac.md','installation-windows.md']) {
  const s=read(p);
  assert.match(s,/If removal was attempted with the DAW open/);
  assert.match(s,/1\.1\.59/);
  assert.match(s,/reinstalling does not prove/i);
 }
 for(const p of ['installation-mac.ja.md','installation-windows.ja.md']) {
  const s=read(p);
  assert.match(s,/DAWを開いたまま削除を試した場合/);
  assert.match(s,/再インストールしただけでは/);
 }
});
