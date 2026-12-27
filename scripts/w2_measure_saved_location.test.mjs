import test from 'node:test'; import assert from 'node:assert/strict'; import fs from 'node:fs'; import path from 'node:path';
const root=process.env.W2_ROOT||process.cwd(), read=f=>fs.readFileSync(path.join(root,'juce_shell/src',f),'utf8');
test('normal saved notice supplies explicit verified location action',()=>{
 const s=read('HyphaMeasureOpen.h');
 assert.match(s,/locationButton.onClick = \[this\][\s\S]*?previousCopy \|\| state != State::saved \|\| ! isVisible\(\)[\s\S]*?file.isSymbolicLink\(\)[\s\S]*?fingerprint \(file, size\)[\s\S]*?\*current != \*savedContent[\s\S]*?file.revealToUser\(\)/);
 assert.match(s,/folder == juce::File::getSpecialLocation \(juce::File::userDocumentsDirectory\)\s*\? i18n::tr \("Documents"\) : folder.getFileName\(\)/);
 assert.match(s,/named \+ " \/\\n" \+ file.getFileName\(\)/);
 assert.match(s,/locationButton.setVisible \(state == State::saved && ! previousCopy\)/);
 assert.match(s,/LabelPolicy::fixed/);
 assert.match(read('HyphaJapaneseObservatory.cpp'),/Show saved file location.*保存したファイルの場所を表示/);
});
test('button rechecks editor visibility and blind scope and removes hidden path description',()=>{
 const s=read('HyphaMeasureOpen.h'), e=read('PluginEditorFeedback.cpp');
 assert.match(e,/measureSavedNotice.mayReveal = \[this\][\s\S]*?layoutMeasureSavedNotice\(\);[\s\S]*?isVisible\(\) && ! informationBlockedByBlind\(\)/);
 assert.match(s,/! mayReveal \|\| ! mayReveal\(\)/);
 assert.match(s,/if \(mayReveal\(\) && isVisible\(\) && state == State::saved\) file.revealToUser\(\)/);
 assert.match(s,/if \(! locationButton.isVisible\(\)\) locationButton.setDescription \(\{\}\)/);
});
