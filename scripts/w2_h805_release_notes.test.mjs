import test from 'node:test';import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
const doc=read('docs/release/1.1.60-notes-draft.md');
test('current release draft names exact control and preserves output recovery order',()=>{
 assert.doesNotMatch(doc,/公開前の確認用原稿|Draft for review before publication/);
 assert.doesNotMatch(doc,/Compare menu ▾|比較メニュー ▾/);
 assert.match(doc,/新しいPOSTを1つ挿し、モニターの音量を下げてから、表示された \*\*今すぐ通常の出力に戻す\*\*/);
 assert.match(doc,/insert one new POST, lower the monitor level and choose \*\*Release SIGNAL output now\*\* when offered/);
 assert.match(doc,/Stop a running measurement first/);
});
test('failure and upgrade language in both languages; no current accuracy claim',()=>{
 for(const x of ['保存できない場合','When a save fails','更新後の設定と削除','Settings and removal when upgrading'])assert.ok(doc.includes(x),x);
 assert.match(doc,/以前の記録は、この版で停止中の測定ができた証拠ではありません/);
 assert.match(doc,/not a current DAW result or official certification/);
 assert.match(doc,/対応するKirin OS 1.8.0（MEASUREの結果を読める版）/);
 assert.match(doc,/compatible Kirin OS 1.8.0 build that can read MEASURE results/);
});
test('support table linked from the manuals is not a per-project result', () => {
 const evidence=read('docs/release/1.1.60-daw-feature-evidence.md');
 assert.match(evidence,/Check completion, saving and display in Kirin OS on screen for your own project/);
 assert.match(evidence,/An earlier result does not verify current AUTO or SIGNAL/);
});
