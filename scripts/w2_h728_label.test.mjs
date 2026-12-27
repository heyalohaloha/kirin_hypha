import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';import path from 'node:path';
const r=process.env.W2_ROOT||process.cwd();const read=f=>fs.readFileSync(path.join(r,'juce_shell',f),'utf8');
test('picker row freezes exact name and admits fallback basenames only',()=>{
 const p=read('tools/app_compare_mac/ProductPickerRows.h'),s=read('tools/app_compare_mac/HelperProductSelectionSession.h');
 assert.match(p,/cleanedName\(app.localizedName\)[\s\S]*bundleURL.lastPathComponent[\s\S]*executableURL.lastPathComponent/);
 assert.match(p,/auto\* name = label\(row\)[\s\S]*PickerChosenSource\(chosen, epoch, parent, display\)/);
 assert.match(s,/p.birthMicroseconds, p.birthSeconds, chosen.displayName/);
});
test('label is epoch/birth bound, not looked up after receipt or discarded by transport-only UI conditions',()=>{
 const s=read('src/app_compare/PostHelperMacWorkerSession.h')+read('src/app_compare/PostHelperMacWorkerPrivate.h'),p=read('src/app_compare/PostHelperMacProductOwner.h');
 assert.match(s,/verifyPostHelperMacSource\(channel, epoch, report\)[\s\S]*selectedDisplayPid = report.pid;[\s\S]*selectedName = report.displayName/);
 assert.doesNotMatch(s,/const auto label = postAppDisplayName/);
 assert.match(s,/generation==epoch && pid>1 && pid==selectedDisplayPid/);
 assert.match(p,/if \(child && snapshot.selectedPid > 1\)\s*snapshot.selectedName = child->displayNameFor/);
});
test('visible picker report is independent of the selected and start messages',()=>{
 const r=read('tools/app_compare_mac/HelperProductAppReceiver.h'),l=read('src/app_compare/PostHelperMacLaunch.cpp');
 assert.match(r,/orderFrontRegardless[\s\S]*reportPickerShown\(window.isVisible\)/);
 assert.match(l,/PostHelperSelectionKind::shown[\s\S]*if \(launched.pickerShown\) return reject\(\);[\s\S]*if \(!launched.pickerShown\) return reject\(\);/);
});
test('replacement failure keeps the current route and reports no list within 3s',()=>{
 const s=read('src/app_compare/PostHelperSourceReplacement.h');
 assert.match(s,/showLimit = std::chrono::seconds\(3\)/);
 assert.match(s,/if \(commands.keepsComparisonDuringChoice\(\)\)[\s\S]*else fail\(Reason::appListFailed, now\)[\s\S]*return true/);
 assert.match(s,/!session->pickerPresentationReported\(\) && now >= showDeadline/);
});
test('Windows late list is discarded before invoking picker, duplicates kept as exact visible label',()=>{
 const s=read('src/app_compare/PostAppWinProductOwner.h');
 assert.match(s,/displayDeadline = Clock::now\(\)\+std::chrono::seconds\(3\)/);
 assert.match(s,/if \(preview->expired\) \{ preview.reset\(\); return; \}[\s\S]*displaySources/);
 assert.match(s,/auto name = shownName \(preview->rows, preview->rows\[\*row\]\);[\s\S]*?chosen.name = std::move \(name\);/);
});
test('selected blank fallback and both replacement notice surfaces preserve readable next step',()=>{
 const s=read('src/HyphaReferenceAppEntry.h'),p=read('src/HyphaReferenceAppEntryPaint.h');
 assert.match(s,/name.isEmpty\(\) && state.selectedPid>1 && state.generation[\s\S]*Selected app/);
 assert.match(s,/Current app selection kept/);assert.match(p,/Current app selection kept/);
});
