import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';import path from 'node:path';
const r=process.env.W2_ROOT||process.cwd();const read=f=>fs.readFileSync(path.join(r,'juce_shell/src/app_compare',f),'utf8');
test('partial tree, reused leaf and ambiguous parent cannot prove ranking',()=>{
 const s=read('PostAppWinRunningApps.cpp.inc');
 assert.match(s,/GetLastError\(\)!=ERROR_NO_MORE_FILES\) links.clear\(\)/);
 assert.match(s,/readBirth\(leaf.pid\)!=leaf.birth/);
 assert.match(s,/win_tree::provenParent\(leaf,links,readBirth,GetCurrentProcessId\(\),shell\)/);
});
test('existing private direct-volume admission uses the same strict tree proof, never capture expansion',()=>{
 const s=read('PostAppWinDirectSessions.cpp.inc');
 assert.match(s,/return win_tree::belongs\(root,leaf,links,appBirth,GetCurrentProcessId\(\)\)/);
 // A session without a single process still names its creator; only the tree proof admits it.
 assert.match(s,/namesOwner \(/);assert.doesNotMatch(s,/GetProcessId \(&pid\) != S_OK/);
});
