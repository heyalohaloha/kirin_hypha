import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const src=f=>readFileSync('juce_shell/src/'+f,'utf8');
const expected=[
'Image not ready. MENU: Save measurement image (PNG only).',
'Folder unavailable. Save again to another folder.',
'File not replaced. Save again with another name.',
'Image not saved. Save again to another folder.',
'Not attached to Work. Save it from MENU instead.',
'Work connection changed. Not attached; save from MENU.',
'Work unavailable. Not attached; save from MENU.',
'A span unchanged. Open A span again.',
'Version unchanged. Open V Version again.',
'CHECK SET unchanged. Open CHECK SET again.',
'Check unchanged. Open Check again.',
'Reference unchanged. Open B Source again.',
'Cue unchanged. Open Cue again.',
];
function keys(h){
 const b=h.slice(h.indexOf('inline bool isRecoveryNotice'),h.indexOf('inline bool needsTwoLineNotice'));
 return [...b.matchAll(/"([^"]+)"/g)].map(m=>m[1]);
}
// Source model: only new recovery text at the three scoped producers. Unknown long
// producer cannot pass merely because the existing list still has all old members.
function unregistered(producers,list){
 const catalog=new Set(list);
 return producers.filter(x=>x.length>32 && !catalog.has(x));
}
test('all 11 categories and two Work variants have explicit keys and existing visible MENU label',()=>{
 const h=src('HyphaFooterNoticeFont.h'),j=src('HyphaJapaneseNotices.cpp');
 const a=src('PluginEditorCapture.cpp')+src('PluginEditorLifecycle.cpp')+src('PluginEditorReference.cpp');
 assert.deepEqual(new Set(keys(h)),new Set(expected));
 assert.equal(keys(h).length,13);
 for(const k of expected){assert.ok(a.includes('"'+k+'"'),k);assert.ok(j.includes('{ "'+k+'", u8"'),k);}
 assert.ok(src('PluginEditorOperations.cpp').includes('Save measurement image (PNG only)'));
 assert.match(h,/for \(const auto\* key : keys\) if \(text == key\)/);
 assert.doesNotMatch(h,/text.contains \("Open MENU/);
});
test('supported editor widths cap 3/2 lines with the actual text layout count and 14px lower bound',()=>{
 const h=src('HyphaFooterNoticeFont.h'),t=src('HyphaTextStyle.cpp');
 assert.match(h,/context.logicalWidth < 450 \? 3 : 2/);
 assert.match(h,/font.getHeight\(\) > 14.0f && text_style::shownWrappedLineCount/);
 assert.match(h,/const bool linesFit = ! isRecoveryNotice/);
 assert.match(h,/if \(linesFit &&/);
 assert.match(t,/return japaneseLines \(shown, nativeTextFontLike/);
 assert.match(t,/return layout.getNumLines\(\)/);
});
test('unregistered long new recovery producer fails compact coverage (injected negative)',()=>{
 const h=src('HyphaFooterNoticeFont.h'),list=keys(h);
 // The scoped producers contain two pre-existing long non-R2 notices and the generic
 // reference transport refusal. Retain explicit exceptions, not a wording pattern.
 const unchanged=new Set([
  'Another Work attachment is still in progress',
  'Work cannot preserve this observation; save the local PNG instead',
  'Kirin OS could not receive the request',
 ]);
 const lit=code=>[...code.matchAll(/showToast\s*\(\s*"([^"]+)"/g)].map(m=>m[1]);
 const sources=['PluginEditorCapture.cpp','PluginEditorLifecycle.cpp','PluginEditorReference.cpp'].map(src).join('\n');
 const newRecovery=code=>lit(code).filter(x=>!unchanged.has(x));
 assert.deepEqual(unregistered(newRecovery(sources),list),[]);
 assert.deepEqual(unregistered(expected,list),[]);
 const unlisted='Image recovery is unavailable because the source changed. Select the full current measurement image export destination once again in the menu.';
 const changed=sources+'\nshowToast ("'+unlisted+'");';
 assert.deepEqual(unregistered(newRecovery(changed),list),[unlisted]);
 assert.throws(()=>assert.deepEqual(unregistered(newRecovery(changed),list),[]));
});
test('new visible ordinary announcement unchanged; no Blind or stale spoken content',()=>{
 const e=src('PluginEditor.cpp');
 assert.match(e,/text != previousNotice && text.isNotEmpty\(\) && \(card \|\| observatoryView.feedback\(\) == text\)/);
 assert.match(e,/isShowing\(\) && ! informationBlockedByBlind\(\)/);
 assert.match(e,/screenReaderActive\(\)/);
});
