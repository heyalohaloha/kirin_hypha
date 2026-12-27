import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const get=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
const en=get('docs/manual/reference.md');
const ja=get('docs/manual/reference.ja.md');
const ui=get('juce_shell/src/HyphaReferenceAppEntry.h');
const source=get('juce_shell/src/app_compare/PostHelperLifecycle.h');
const pairs=[
 ['permission','Capture permission denied','アプリ音の取得が許可されていない'],
 ['captureUnavailable','No app audio','アプリの音が届かない'],
 ['closed','The selected app closed','選択したアプリが終了しました'],
 ['helperExited','Audio helper exited','音声取得ヘルパーが終了した'],
 ['protectedAudio','Protected audio','保護された音声'],
 ['windowsOutputInvalidated','Windows audio output disconnected','Windowsで音の出力が切れました'],
 ['startFailure','Comparison did not start','比較を開始できなかった'],
 ['deadline','comparison timed out','時間切れになった'],
 ['owner','interrupted','中断した'],
 ['level','Level match not ready','音量合わせが未成立'],
 ['noSignal','No source signal','音源が見つからない'],
 ['unsupportedHostRate','DAW rate unsupported','DAWのサンプルレートが非対応'],
 ['hostRateChanged','The DAW restarted audio processing','DAWが音声処理を再開した'],
 ['noEligibleAppListed','No eligible app was listed','選択できるアプリが表示されませんでした'],
 ['outputDeviceChanged','The Mac output device changed','Macの出力先が変わりました'],
 ['appListFailed','App list did not load','アプリの一覧を読み込めない'],
 ['helperOutdated','APP helper and POST versions differ','APPの補助とPOSTの版が違う'],
 ['volumeRecordsFull','App volumes not restored','戻せていない音量があります'],
 ['volumeLevelsDiffer','App volumes differ','アプリの音量が不ぞろい'],
];
test('all nineteen failure reasons retain next-step help in both manuals',()=>{
 const reasons=source.match(/enum class Reason\s*\{([^}]+)\}/)[1].split(',').map(s=>s.trim()).filter(x=>!['none','returned','stopped'].includes(x));
 assert.deepEqual(reasons.sort(),pairs.map(p=>p[0]).sort());
 for(const [reason,e,j] of pairs){
   assert.ok(ui.includes('case Reason::'+reason+':'),reason);
   for(const [doc,key] of [[en,e],[ja,j]])assert.ok(doc.includes(key),key);
 }
});
test('next steps never conflate normal output with visual success',()=>{
 assert.match(en,/normal DAW output receipt is separate from capture, matching and the selected side/);
 assert.match(ja,/受音、音量合わせ、選択された音、通常のDAW出力への復帰は別々に確認/);
 assert.match(en,/If you choose not to allow the audio capture, end the comparison/);
 assert.match(ja,/許可しない場合は比較を終了/);
 assert.match(en,/Do not attempt to capture or compare it/);
});
test('helper updates remain official, platform-specific; ordinary permission is not bypassed',()=>{
 assert.match(en,/APP helper and POST versions differ \(Mac\)/);
 assert.match(en,/official Hypha installer[\s\S]*do not replace the helper manually/);
 assert.match(ja,/補助だけを手動で置き換えません/);
 assert.match(en,/Mac helper instructions do not apply/);
});
