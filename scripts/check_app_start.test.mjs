import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';

const read = file => readFileSync(new URL('../juce_shell/' + file, import.meta.url), 'utf8');
const post = file => read('src/app_compare/' + file);
const helper = file => read('tools/app_compare_mac/' + file);

test('only the verified private child with independent responsibility may launch', () => {
  const launch = post('PostHelperMacLaunch.cpp');
  assert.match(launch, /responsibility_spawnattrs_setdisclaim[^;]+weak_import/);
  assert.match(launch, /inspectPostHelperMacBundle\(productVersion\)[\s\S]*POSIX_SPAWN_CLOEXEC_DEFAULT[\s\S]*responsibility_spawnattrs_setdisclaim == nullptr\s*\|\| responsibility_spawnattrs_setdisclaim\(&attributes.attrs, 1\) != 0\)\s*return \{Result::State::spawnFailed, admitted\};[\s\S]*::posix_spawn\(&pid, helperExecutable, &files.actions, &attributes.attrs,/);
  assert.equal(launch.match(/::posix_spawn\(/g).length, 1);
  assert.match(helper('AudioCaptureInfo.plist'), /NSAudioCaptureUsageDescription<\/key>\s*<string>[^<]+/);
});

test('only a typed refusal reports permissions, never EOF, a timeout or silent PCM', () => {
  const tap = helper('SelectedProcessTap.mm');
  assert.match(tap, /status == kAudioDevicePermissionsError \? StartResult::permissionDenied/);
  const worker = post('PostHelperMacWorkerSession.h');
  assert.match(worker, /got == 0\) return unavailable\(Event::helperClosed\)/);
  assert.match(worker, /completedAt >= nativeReadyFrameDeadline\)\s*return unavailable\(Event::timedOut\)/);
  assert.match(worker, /case NativeRefusal::permission: return unavailable\(Event::permissionDenied\)/);
  assert.match(worker, /readPostHelperNativeReady[\s\S]*verifyRunningPostHelper[\s\S]*verifyPostHelperMacSource[\s\S]*nativeReadyReceipt = receipt/);
  assert.doesNotMatch(tap, /protectedAudio|protectedSource/);
});

test('each terminal APP error has its own short Japanese explanation', () => {
  const entry = read('src/HyphaReferenceAppEntry.h');
  const catalog = read('src/HyphaJapaneseReference.cpp');
  const messages = new Set();
  for (const reason of ['permission', 'closed', 'helperExited', 'deadline', 'protectedAudio',
                        'captureUnavailable', 'owner', 'startFailure', 'level', 'noSignal']) {
    const key = entry.match(new RegExp('case Reason::' + reason + ': return hypha::i18n::tr \\("([^"]+)"\\)'))?.[1];
    assert.ok(key, reason);
    const row = catalog.split('\n').find(line => line.includes('"' + key + '"'));
    const japanese = row?.match(/u8"([^"]+)"/)?.[1];
    assert.ok(japanese && japanese.length <= 24, reason);
    messages.add(japanese);
  }
  assert.equal(messages.size, 10);
  assert.match(entry, /case Reason::none:[\s\S]*break;[\s\S]*tr \("Choose an app to compare."\)/);
});

test('only the current verified choice contributes a transient app label and a Start hint', () => {
  const worker = post('PostHelperMacWorkerSession.h');
  assert.match(worker, /owner\.observeChoice\([\s\S]*postAppDisplayName\([\s\S]*verifyPostHelperMacSource\(channel, epoch, report\)\)\s*selectedName = label/);
  assert.match(post('PostAppDisplayName.mm'), /runningApplicationWithProcessIdentifier:pid[\s\S]*localizedName/);
  assert.match(post('PostHelperMacProductOwner.h'), /Phase::ready && controlSessionAuthenticated\(snapshot.generation\)\)\s*snapshot.selectedName = child->displayName/);
  assert.match(read('src/HyphaReferenceAppEntry.h'), /if \(ready\) return readyMessage \(snapshot.selectedName\)/);
  assert.match(read('src/HyphaJapaneseReference.cpp'), /%1 と比較できます。開始を押してください。/);
});

test('after a successful selection the hidden picker keeps servicing Start and Close', () => {
  assert.match(helper('HelperProductChooserOwner.h'), /s.reported = s.selection.reportSelection/);
  const receiver = helper('HelperProductAppReceiver.h');
  assert.match(receiver, /while \(hiddenAfterChoice \|\| window.isVisible\)[\s\S]*! hiddenAfterChoice && ! window.isVisible[\s\S]*lifetime.service\(\)[\s\S]*lifetime.selectionReported\(\)[\s\S]*hiddenAfterChoice = true;\s*\[window orderOut:nil\]/);
});

test('product Start measures verified pairs off the callback before publishing a safe gain', () => {
  const output = post('AppCompareRefOutput.h');
  assert.match(post('PostHelperMacWorkerSession.h'), /route.armQuiescent\(format, epoch, true\)/);
  assert.match(output, /audioReader\.assemble[\s\S]*attenuation < 0.0f[\s\S]*matchQueue->copy[\s\S]*return noOutput\(\);[\s\S]*beforeOutput\(\)/);
  const callback = output.slice(output.indexOf('bool render ('), output.indexOf('private:'));
  assert.doesNotMatch(callback, /planMatch|publishMatch|new |\.push_back|std::mutex|sleep_for/);
  assert.match(post('PostAppMatch.h'), /planMatch\(a.facts\(\), e.facts\(\), epoch\)[\s\S]*admissiblePlan\(plan, epoch\)[\s\S]*route\.publishMatch\(plan\)/);
  assert.match(post('PostHelperMacProductOwner.h'), /admitObservedAudio[\s\S]*serviceMatch\(\)[\s\S]*observeAudibleCallback/);
  assert.match(read('src/PluginProcessorAudition.cpp'), /clock_gettime_nsec_np \(CLOCK_UPTIME_RAW\)/);
  assert.match(helper('HelperProductTapAudioOwner.h'), /turn < slots;[\s\S]*sendOne\(authorized\)/);
});
