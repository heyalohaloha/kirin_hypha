import {readFileSync, mkdtempSync, mkdirSync, writeFileSync, rmSync} from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import assert from 'node:assert/strict';
import {test} from 'node:test';
const read = p => readFileSync(new URL('../' + p, import.meta.url), 'utf8');
test('UTF-8 names and decimal/line endings survive ordinary local storage', () => {
  const tmp = mkdtempSync(path.join(os.tmpdir(), 'hypha-win-doc-fixture-'));
  try {
    const folder = path.join(tmp, '日本 例', 'OneDrive 仮', ...Array(10).fill('案件 ' + 'x'.repeat(26)));
    mkdirSync(folder, {recursive:true});
    assert.ok(folder.length > 260);
    for (const [leaf, payload] of Object.entries({'結果.hyphameasure':'{"pre":-23.1,"post":-29.2}', '結果.csv':'pre,post\r\n-23.1,-29.2\r\n', '設定.json':'{"mode":"AUTO"}\n', '記録.json':'{"record":false}\r\n'})) {
      const filename = path.join(folder, leaf);
      writeFileSync(filename, payload, {encoding:'utf8',flag:'wx'});
      assert.equal(readFileSync(filename, 'utf8'), payload);
      assert.throws(() => writeFileSync(filename, 'must not replace', {flag:'wx'}), {code:'EEXIST'});
    }
  } finally { rmSync(tmp, {force:true,recursive:true}); }
});
test('only the final native move uses the extended path; write checks and no-replace remain', () => {
  const move = read('juce_shell/src/HyphaMeasureLocalFileMove.cpp');
  const save = read('juce_shell/src/HyphaMeasureLocalFile.h');
  assert.match(move, /MoveFileExW \(from.c_str\(\), to.c_str\(\), MOVEFILE_WRITE_THROUGH\)/);
  assert.doesNotMatch(move, /MOVEFILE_REPLACE_EXISTING/);
  assert.match(save, /permitMutation \(file\)[\s\S]+installWithoutReplace \(stage, file\)/);
  assert.match(save, /KIRIN_MEASURE_FILE_JSON_ONLY/);
});
