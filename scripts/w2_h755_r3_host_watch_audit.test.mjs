import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const source=fs.readFileSync(new URL('../juce_shell/src/app_compare/WinHostWindowWatch.cpp',import.meta.url),'utf8');
const choose=(thread,windows)=>windows.filter(x=>x.thread===thread&&x.visible&&x.caption&&!x.owner).reduce((best,x)=>!best||x.area>best.area?x:best,null)?.id;
const window=(id,area,thread=1)=>({id,area,thread,visible:true,caption:true,owner:false});
const dispatch=(watched,kind,id,wParam=true)=>watched===id&&(kind==='destroy'||kind==='endSession'&&wParam);
test('headless DAW has no watch, next POST recovery only',()=>{
 assert.match(source,/window = Hook::mainWindowOfThisThread\(\);\s*if \(! window\) return;/);
 assert.equal(choose(1,[]),undefined);
});
test('two main windows: largest close triggers while smaller remains; reverse close missed',()=>{
 assert.match(source,/if \(area > found.area\) found = \{ candidate, area \}/);
 const watched=choose(1,[window('primary',100),window('secondary',80)]);
 assert.equal(watched,'primary');assert.equal(dispatch(watched,'destroy','primary'),true);
 assert.equal(dispatch(watched,'destroy','secondary'),false);
});
test('another window foreground does not change pinned HWND; substitute window on exit not monitored',()=>{
 assert.match(source,/watch->window == closed/);
 const watched=choose(1,[window('primary',100),window('other',80)]);
 assert.equal(dispatch(watched,'destroy','other'),false);
 assert.equal(dispatch(watched,'destroy','primary'),true);
});
test('sign out: confirmed message only for pinned HWND triggers; cancelled sign out does not',()=>{
 assert.match(source,/WM_ENDSESSION && message.wParam != 0/);
 assert.equal(dispatch('primary','endSession','other'),false);
 assert.equal(dispatch('primary','endSession','primary',false),false);
 assert.equal(dispatch('primary','endSession','primary',true),true);
});
test('two POST: same thread both callbacks, other thread does not have own hook',()=>{
 assert.match(source,/static std::vector<WinHostWindowWatch\*> all/);
 assert.match(source,/static HHOOK only = nullptr/);
 assert.match(source,/if \(! Hook::hook\(\)\)\s*Hook::hook\(\) = SetWindowsHookExW/);
 assert.equal(['primary','primary'].filter(x=>dispatch(x,'destroy','primary')).length,2);
 assert.equal(choose(2,[window('primary',100,1)]),undefined);
});
