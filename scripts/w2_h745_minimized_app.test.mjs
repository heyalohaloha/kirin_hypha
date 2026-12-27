import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const read=f=>fs.readFileSync('juce_shell/src/app_compare/'+f,'utf8');
test('iconic exception still requires original visible top-level eligibility',()=>{
 const w=read('PostAppWinRunningApps.cpp.inc');
 assert.match(w,/! IsWindowVisible \(window\).*GetAncestor \(window, GA_ROOT\)/);
 assert.match(w,/win_minimized::visibleGeometry\([^\n]+IsIconic\(window\)/);
 assert.match(w,/if \(! IsIconic\(frame\)\) return TRUE/);
 assert.match(w,/needsPackagedResolution = true/);
 assert.match(w,/pid != owner && frameBirth/);
});
test('existing selected-app grant and same-user birth proof remain separate; no broker list source',()=>{
 const w=read('PostAppWinCapture.cpp'),f=read('PostAppWinMinimizedIdentity.cpp.inc');
 assert.match(w,/if\(window.needsPackagedResolution && \(!com \|\| !minimized_listing::resolve/);
 assert.match(w,/strictActive=activeForRanking\(true,&certain\)/);
 assert.match(w,/if\(!certain\)strictActive.clear\(\)/);
 assert.match(w,/window.child \|\| window.needsPackagedResolution/);
 assert.match(w,/row.window.current\(\) && winCurrentSource \(row.source\)/);
 assert.match(f,/ApplicationFrameHost\.exe/);
 assert.match(f,/GetPackageFullName/);assert.match(f,/GetApplicationUserModelId/);
 assert.match(f,/SHGetPropertyStoreForWindow/);assert.match(f,/PKEY_AppUserModel_ID/);
 assert.match(f,/if\(!processId\(process.value,same\)\|\|id!=same\)continue/);
 assert.match(f,/!excluded.excludes\(pid,localPath/);
 assert.match(f,/born!=selected.birth/);
 assert.doesNotMatch(f,/ActivateAudioInterface|SetMasterVolume|SetMute|SetValue\s*\(/);
});
