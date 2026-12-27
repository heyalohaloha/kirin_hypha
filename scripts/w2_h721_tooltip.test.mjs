import assert from 'node:assert/strict';import test from 'node:test';import fs from 'node:fs';import path from 'node:path';
const root=(process.env.W2_ROOT || process.cwd());const read=f=>fs.readFileSync(path.join(root,'juce_shell/src',f),'utf8');
test('real pointer ownership is checked independently of mouseExit',()=>{
 const s=read('HyphaHoverHelpPreference.h');
 assert.doesNotMatch(s,/isForegroundProcess\(\)/); // 別 process で plug-in を動かす host では常に偽になる
 assert.match(s,/getScreenBounds\(\)\.contains \(juce::Desktop::getMousePosition\(\)\)/);
 assert.match(s,/getComponentUnderMouse\(\)/);assert.match(s,/owner->isParentOf \(under\)/);
 assert.match(s,/if \(!pointerBelongsToEditor\(\)\) hideTip\(\)/);
});
test('blocked or pressed controls emit no new help, editor timer retires existing tip',()=>{
 const s=read('HyphaHoverHelpPreference.h');
 assert.match(s,/component\.isCurrentlyBlockedByAnotherModalComponent\(\)[\s\S]{0,120}return \{\};/);
 assert.match(read('PluginEditorLifecycle.cpp'),/timerCallback\(\)\s*\{\s*tooltip\.retireOutsideEditor\(\)/);
 assert.match(read('PluginEditorHelpLine.cpp'),/active && tooltip\.pointerBelongsToEditor\(\)/);
});
test('Mac shared app wait is reset on both observed hidden routes',()=>{
 for(const f of ['PluginEditorLifecycle.cpp','PluginEditorObservatory.cpp'])assert.match(read(f),/\(JUCE_WINDOWS \|\| JUCE_MAC\) && defined \(KIRIN_HYPHA_APP_REF_TRIAL\)[\s\S]{0,100}referenceAppEntry\.retireWaitPresentation\(\)/);
});
