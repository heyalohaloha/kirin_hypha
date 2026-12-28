import {readSplitSource} from './h830/read_split_source.mjs';
import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
const root=process.env.H762_SOURCE || path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const read=n=>readSplitSource(path.join(root,'juce_shell/src',n),'utf8');
test('attachment/save failures offer exactly one existing next UI action without automatic retry',()=>{
 const capture=read('PluginEditorCapture.cpp'), lifecycle=read('PluginEditorLifecycle.cpp'),menu=read('PluginEditorMenu.cpp');
 // H788-R2（06:18 の短文化の決め）で知らせの文を替えた。押す物は MENU の 1 つだけ。
 assert.match(capture,/Image not saved\. Save again to another folder\./);
 assert.match(capture,/Work connection changed\. Not attached; save from MENU\./);
 for(const cause of ['Work connection changed. Not attached; save from MENU.','Work unavailable. Not attached; save from MENU.','Not attached to Work. Save it from MENU instead.'])
  assert.ok(lifecycle.includes(cause),cause);
 assert.match(menu,/Connection request is no longer available\\nConnect from Kirin OS/);
 assert.match(read('HyphaJapaneseMenus.cpp'),/"Connect from Kirin OS", u8"Kirin OSから接続します"/);
 assert.match(read('HyphaJapaneseMenus.cpp'),/"Save measurement image \(PNG only\)", u8"/);
});
test('known save branches retain specific action; generic IO failure has one diagnosis step without alternatives',()=>{
 const h=read('HyphaMeasureLocalFile.h'),ja=read('HyphaJapaneseObservatory.cpp');
 // H769（B-12771）で、JSON と CSV・測定結果の失敗は「書ける別のフォルダーを選ぶ」の 1 つの操作になった。
 for(const phrase of ['Neither file was saved. Choose another writable folder with free space.','The result was not saved. Choose another writable folder with free space.','The SOUND result was not saved. Choose another writable folder with free space.']){
  assert.ok(h.includes('"'+phrase+'"'),phrase);
  assert.ok(ja.includes('"'+phrase+'", u8"'),phrase);
 }
 assert.doesNotMatch(h,/free space, (then|or) choose/);
 assert.match(h,/JSON saved\. CSV could not be saved\./);
 assert.match(h,/Use the \.hyphameasure extension/);
 assert.match(h,/That name is already in use\. Choose another name/);
 assert.match(h,/SOUND result changed\. Nothing was saved/);
});
test('compact feedback reads and hovers the same translated sentence as paint after language change',()=>{
 const s=read('HyphaFeedbackStrip.h');
 assert.match(s,/const auto spoken = i18n::tr \(text\)/);
 assert.match(s,/feedback == text && getTitle\(\) == spoken && getTooltip\(\) == spoken/);
 assert.match(s,/setTitle \(spoken\);\s*setTooltip \(spoken\)/);
 assert.match(s,/footer_notice_font::draw \(g, context, feedback, room\)/);
});
test('compact one-step recovery may reserve enough wrapped lines rather than hiding its only action',()=>{
 const h=read('HyphaFooterNoticeFont.h');
 assert.match(h,/oneStepRecoveryNotice \(const juce::String& text\)/);
 assert.match(h,/endsWith \("\\nConnect from Kirin OS"\)/);
 assert.match(h,/endsWith \("\\nSave measurement image \(PNG only\)"\)/);
 assert.match(h,/endsWith \("Check folder access and free space\."\)/);
 assert.match(h,/oneStepRecoveryNotice \(text\) \? 4 : text == monoStereoOnlyNotice \? 3 : 2/);
 assert.match(h,/wrappedHeight \(context, text, room.getWidth\(\)\) <= room.getHeight\(\)/);
});
