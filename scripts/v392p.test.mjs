import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read = p => readFileSync(new URL('../'+p,import.meta.url),'utf8');
const app = name => read('juce_shell/src/app_compare/'+name);
test('APP native destination checks the staged write before changing doubles',()=>{
  assert.match(read('juce_shell/src/PluginProcessorPrecision.cpp'),/authorizeNative[\s\S]*buffer\.setSample/);
  assert.match(read('juce_shell/src/PluginProcessorAudition.cpp'),/&writtenAudibleApp, isUsingDoublePrecision\(\) \? &appNativeWrite : nullptr/);
});
test('IOProc destruction failure reaches the fatal fence before queue clear',()=>{
  assert.match(read('juce_shell/tools/app_compare_mac/SelectedProcessTap.mm'),/s\.shutdown\.stop[\s\S]*AudioDeviceDestroyIOProcID/);
  assert.match(read('juce_shell/tools/app_compare_mac/HelperProductTapAudioOwner.h'),/requireTapFence\(tap.stop\(\)\);\s*queue.clearQuiescent/);
});
test('sender and partial frame share the 700 ms bound',()=>{
  assert.match(app('PostHelperMacAudioPump.h'),/framing\.expired\(frameStart, now\)/);
  assert.match(app('PostHelperAudioFraming.h'),/frameTimeout = .*milliseconds\(700\)/);
  assert.match(read('juce_shell/tools/app_compare_mac/HelperProductAudioSender.h'),/milliseconds\(700\)/);
});
test('Windows accounts for late handoff before qualifying gain',()=>{
  assert.match(app('PostAppWinCapture.cpp.inc'),/route.lastInputWasLate\(\)[\s\S]*finishSubmission/);
  assert.match(app('PostAppWinCapture.cpp'),/WinAppPacketResult::dropped\) continue;[\s\S]*qualifiedStamp = monitor[\s\S]*lastPacket =/);
});
test('closed picker drains before a single new launch, retaining the mailbox',()=>{
  assert.match(app('PostHelperSourceReplacement.h'),/closing && occupied\(\) && commands\.idle\(\)[\s\S]*if \(!deferred\) deferred = nextEpoch;\s*return true/);
  assert.match(app('PostHelperSourceReplacement.h'),/if \(deferred && !occupied\(\)\) start\(std::exchange\(deferred, 0\), now\)/);
  assert.match(app('PostHelperWorkerDispatch.h'),/if \(intercept\(queued->action\)\)\s*return true;[\s\S]*mailbox\.revoke/);
});
test('local diagnostic reads final capacity and QoS outcome',()=>{
  assert.match(app('PostHelperMacLaunch.cpp'),/getsockopt[\s\S]*qos/);
  assert.match(app('PostHelperMacService.cpp'),/qosResult = ::pthread_set_qos/);
});
test('APP manual describes conditional match and recovery',()=>{
  assert.match(read('docs/manual/reference.ja.md'),/10秒ずつを目安に、有効な測定区間が揃うと音量が合います[\s\S]*新しい音が届くまで無音になり、届いたところから再生が続きます/);
  assert.match(read('docs/manual/reference.md'),/seconds per side of valid measurement intervals[\s\S]*comparison is still active/);
});
test('Windows AUTO evidence distinguishes continuous series from independent presses',()=>{
  for(const file of ['docs/hypha_u07q.md','docs/release/1.1.60-daw-feature-evidence.md'])
    assert.match(read(file),/AUTO全音量段[\s\S]*AUTO連続測定[\s\S]*AUTO中断・復帰[\s\S]*AUTO完走・保存/);
});
test('only a successful press owns the registry across stages',()=>{
  const registry=read('juce_shell/src/signal/ProductRegistry.cpp')+read('juce_shell/src/signal/ProductRegistryCollect.h');
  assert.match(registry,/owner\.press \([\s\S]*p->control/);
  assert.match(registry,/owner\.advance \([\s\S]*s\.retire/);
  assert.match(registry,/addStoppedObserver/);
  const controller = read('juce_shell/src/signal/ProductController.cpp');
  assert.match(controller,/state\.otherMeasurement \? "BLOCKED OTHER MEASUREMENT"[\s\S]*nextRequestStatus[\s\S]*nextBlock \? nextBlock : reason/);
  assert.match(controller,/else if \(nextBlock\)\s+label = nextBlock/);
  assert.match(read('juce_shell/src/HyphaJapaneseMeasureStops.cpp'),/別の測定の終了まで待機/);
});
