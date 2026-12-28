import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const mac = new URL('../juce_shell/tools/app_compare_mac/',import.meta.url);
const r=fs.readFileSync(new URL('ProductPickerRows.h',mac),'utf8');
const s=fs.readFileSync(new URL('ProductPickerSheet.h',mac),'utf8');
const ja=fs.readFileSync(new URL('ja.lproj/Localizable.strings',mac),'utf8');
test('clicked row with known exit or reuse becomes local departed, not a token',()=>{
 assert.match(r,/ConfirmFailure \{ none, departed, unavailable \}/);
 assert.match(r,/const bool replaced = current.pid == shown.pid[\s\S]*current.birthSeconds != shown.birthSeconds/);
 assert.match(r,/displayed.app.terminated \|\| replaced[\s\S]*ConfirmFailure::departed/);
 assert.match(r,/retire\(\);\s*if \(chosen.pid <= 1\)\s*return \{\}/);
});
test('failed explicit click refreshes same window, no IPC result on successful refresh',()=>{
 assert.match(s,/rows->confirm\(epoch,[\s\S]*&failure\)/);
 assert.match(s,/if \(failure != ProductPickerRows::ConfirmFailure::none\)[\s\S]*peerCurrent\(epoch, parentPid\)[\s\S]*retireProductPicker\(currentOwner\);[\s\S]*presentProductPickerSheet\(currentOwner, epoch, helperPid, parentPid,[\s\S]*notice\)\) return;[\s\S]*returned\(std::move\(token\)\)/);
 assert.match(s,/std::make_shared<ProductPickerRows>\(\)/);
 assert.match(s,/NSWorkspace.sharedWorkspace.runningApplications/);
});
test('old row sender cannot select an index in refreshed snapshot',()=>{
 assert.match(s,/sender.window != self.panel \|\| !\[self.keys containsObject:sender\]/);
 assert.match(s,/self.finish = nil;\s*done\(sender.tag\)/);
 assert.match(s,/target.finish = nil;\s*target.panel = nil/);
});
test('exit text local English/Japanese and existing zero candidate text retained',()=>{
 assert.match(s,/That app has quit\. Choose another app\./);
 assert.match(ja,/"That app has quit\. Choose another app\." = "このアプリは終了しました。別のアプリを選びます。";/);
 assert.match(s,/!rows.empty\(\) && refreshNotice.length != 0/);
 assert.match(s,/NSLocalizedString\(@"No apps available", nil\)/);
});
test('ordinary open remains snapshot and explicit choice only',()=>{
 assert.match(r,/epoch <= lastEpoch/);
 assert.match(r,/selection.open\(epoch\)/);
 assert.match(s,/if \(failure != ProductPickerRows::ConfirmFailure::none\)/);
 assert.doesNotMatch(s,/NSTimer|scheduleRepeating|performSelector:.*afterDelay/);
});
