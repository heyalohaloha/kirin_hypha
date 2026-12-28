import test from 'node:test';
import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
const file=p=>readFileSync(new URL('../../'+p,import.meta.url),'utf8');
const win=file('docs/manual/u07q/u07q-win-plan.ps1');
const native=file('juce_shell/cmake/U07Q.cmake');
const controller=file('juce_shell/cmake/ProductSignal.cmake');
const hints=file('juce_shell/src/u07q/ProductHints.cpp');
test('Plan prints approved explicit candidate without write; all subsequent actions verify exact clean source',()=>{
 assert.match(win,/Mandatory=\$true.*ValidatePattern\('\^\[0-9a-f\]\{40\}\$'\).*\$ExpectedCommit/);
 assert.doesNotMatch(win,/55ff80bd|v33z8/i);
 const plan=win.slice(win.indexOf('if ($Action -eq "Plan")'),win.indexOf('AssertRegularPath $Src'));
 assert.match(plan,/expected=\$Expected; source=\$Src; build=\$Build/);
 assert.doesNotMatch(plan,/Exec |New-Item|Copy-Item/);
 const ready=win.slice(win.indexOf('AssertRegularPath $Src'),win.indexOf('$TrialBase'));
 assert.match(ready,/rev-parse --verify HEAD[\s\S]*?\$Observed -cne \$Expected[\s\S]*?status --porcelain/);
 assert.match(ready,/Exec cmake \$Configure[\s\S]*?Exec cmake \$BuildArgs[\s\S]*?Exec ctest \$TestArgs[\s\S]*?Set-Content -LiteralPath \$BuildReceipt/);
 assert.match(ready,/\$receipt.commit -cne \$Expected/);
});
test('build, Stage, and Collect remain in their isolated roles; no same-id overwrite or evidence substitution',()=>{
 assert.match(win,/if \(\$Action -eq "Stage"\) \{ "bundles" \} else \{ "evidence" \}/);
 assert.match(win,/Existing trial artifact cannot be overwritten/);
 assert.match(win,/AssertRegularPath \$Pair\[0\][\s\S]*?KirinU07QBridge.dll/);
 assert.match(win,/\$Report.commit -cne \$Expected[\s\S]*?\$Declared.Value -cne \$Actual[\s\S]*?Copy-Item -LiteralPath \(Join-Path \$Evidence \$n\)[\s\S]*?Value -cne \$Copied/);
 assert.doesNotMatch(win,/--install|Stop-Process|Start-Process/);
});
test('private qualification excludes product controller and supplies its two editor symbols',()=>{
 assert.match(controller,/if\(NOT KIRIN_HYPHA_U07Q\)[\s\S]*?ProductController.cpp/);
 assert.match(native,/src\/u07q\/Controller.cpp src\/u07q\/Evidence.cpp src\/u07q\/ProductHints.cpp/);
 assert.match(hints,/::signalProductTransientBlock\(\) const noexcept[\s\S]*?return nullptr/);
 assert.match(file('juce_shell/src/PluginProcessor.h'), /signalProductReleaseHint\(\) noexcept;/);
 assert.match(hints,/::signalProductReleaseHint\(\) noexcept[\s\S]*?ReleaseObservation::other/);
 assert.match(native,/PRE_LINK[\s\S]*?copy_if_different[\s\S]*?_U07QBridgeCopy ALL/);
 assert.match(win,/Release"\s*,"--target"\s*,"KirinHyphaPRE_VST3"\s*,"KirinHyphaPOST_VST3"/);
});
