import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
const root=process.env.H762_SOURCE || path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
test('troubleshooting reproduces the current one-step actions and separates safety facts',()=>{
 const s=fs.readFileSync(path.join(root,'docs/manual/troubleshooting.md'),'utf8');
 for(const phrase of ['Pick the same value with **Choose device buffer**','Keep playback stopped','The setting alone does not confirm stopped processing',
    'Prepare the source level in Kirin OS. A stays live.','Check folder access and free space.','Connect from Kirin OS.',
    'Keep the Setup log and ask this computer’s administrator to review it','再生は止めたまま','設定値だけでは停止中の処理は確認できません',
    'Kirin OSで音源の音量を解析します','書き込み権限と空き容量を確認します','Kirin OSから接続します'])
    assert.ok(s.includes(phrase),phrase);
 assert.match(s,/SOUND measures a playing song, not a substitute stopped-test result/);
 assert.match(s,/same-POST checklist/);
 assert.match(s,/A dash or missing value is not zero/);
});
