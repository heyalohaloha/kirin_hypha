import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import {test} from 'node:test';
const read = p => readFileSync(new URL('../juce_shell/src/app_compare/' + p, import.meta.url), 'utf8');
test('Windows capture keeps normal explicit stop, native HRESULT and packet release separate', () => {
  const text = read('PostAppWinCapture.cpp');
  assert.match(text, /SetEventHandle[\s\S]+if \(FAILED \(hr\)\) return error \(hr\);\s+hr = client->GetService[\s\S]+if \(FAILED \(hr\)\) return error \(hr\);/);
  assert.match(text, /if \(cancel.load\(\)\) return End::stopped;\s+hr = client->Start/);
  assert.match(text, /ReleaseBuffer \(frames\);\s+if \(FAILED \(hr\)\) return error \(hr\);\s+if \(result == WinAppPacketResult::ended\) return winStoppedSubmission/);
  assert.match(text, /AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK/);
  assert.match(text, /PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE/);
});
test('route invalidation and true ordinary A are still independent after retirement', () => {
  const owner = read('PostAppWinProductOwner.h');
  assert.match(owner, /commands\.observeReturnProof \(host\.aEpoch, host\.aCallback, host\.hostCallback, host\.hostLive, host\.idleDismissal\);/);
  const commands = read('PostHelperRefCommands.h');
  assert.match(commands, /if \(!hostLive && idleDismissal && idleDismissal == awaitingAEpoch\)\s*awaitingAEpoch = 0;/);
  assert.match(commands, /if \(aEpoch != 0 && aEpoch == awaitingAEpoch\s*&& aCallback != 0 && aCallback <= hostCallback\)\s*awaitingAEpoch = 0;/);
  assert.match(owner, /ending == WinCaptureEnd::outputInvalidated\) return fail \(Event::windowsOutputInvalidated/);
  assert.match(owner, /commands.observeCaptureEnded \(epoch, proof, reason\);\s+retire\(\);/);
});

test('Windows capture reports an expired source timestamp or receiver deadline as timeout', () => {
  const text = read('PostAppWinCapture.cpp');
  assert.match(read('PostAppWinCapture.cpp.inc'), /if \(decision.end == WinAppPacketEnd::timeout\) route.expireFrame\(\);\s*return Result::ended;/);
  assert.match(text, /if \(result == WinAppPacketResult::ended\) return winStoppedSubmission \(cancel.load\(\),\s*WaitForSingleObject \(process.value, 0\) == WAIT_TIMEOUT, route.frameExpired\(\)\)/);
});
