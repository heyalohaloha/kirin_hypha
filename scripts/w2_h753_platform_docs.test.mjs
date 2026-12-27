import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
test('Windows requirements distinguish x64 build from unqualified ARM64 hosts',()=>{
 const readme=read('README.md');
 const requirements=readme.split('## Requirements')[1].split('## ')[0];
 assert.match(read('scripts/windows/kirin-hypha-installer.iss'),/^ArchitecturesAllowed=x64os$/m);
 assert.match(requirements,/Windows 10 or 11, x64/);
 assert.match(requirements,/Windows ARM64[^.]*not verified/);
});
test('English and Japanese Reference instructions disclose Windows manual source re-selection',()=>{
 const source=read('juce_shell/src/reference_audition/ReferenceRuntimeSourcePreparation.cpp');
 assert.match(source,/#if JUCE_WINDOWS[\s\S]*?endReattachForManualSelectionLocked \(generation\);[\s\S]*?reference_reattach_choose_source/);
 assert.match(read('docs/manual/reference.md'),/On Windows, if a Version source becomes unavailable and then reconnects, choose it again when the notice asks/);
 assert.match(read('docs/manual/reference.ja.md'),/Windowsで、Versionの音源が一度使えなくなってからつながり直した時は、案内に沿って音源を選び直します/);
});
