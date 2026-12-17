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
    const key = entry.match(new RegExp('case Reason::' + reason
      + ': return (?:app_compare::appCaptureOsSupported\\(\\) \\? )?hypha::i18n::tr \\("([^"]+)"\\)'))?.[1];
    assert.ok(key, reason);
    const row = catalog.split('\n').find(line => line.includes('"' + key + '"'));
    const japanese = row?.match(/u8"([^"]+)"/)?.[1];
    assert.ok(japanese && japanese.length <= 24, reason);
    messages.add(japanese);
  }
  assert.equal(messages.size, 10);
  assert.match(entry, /case Reason::none:[\s\S]*break;[\s\S]*tr \("Choose an app to compare."\)/);
});

test('an APP failure on an OS older than APP needs says which OS, not only that it failed', () => {
  // The plug-in installs on macOS 12 and Windows 10, but APP needs macOS 14.2
  // process taps or Windows process loopback (Build 20348, Windows 11).
  const entry = read('src/HyphaReferenceAppEntry.h');
  const os = read('src/app_compare/AppCompareOsSupport.h');
  const catalog = read('src/HyphaJapaneseReference.cpp');
  for (const reason of ['helperExited', 'deadline', 'startFailure', 'captureUnavailable'])
    assert.match(entry, new RegExp('case Reason::' + reason
      + ': return app_compare::appCaptureOsSupported\\(\\) \\? hypha::i18n::tr \\("[^"]+"\\) : app_compare::appCaptureOsReason\\(\\);'));
  assert.match(os, /__builtin_available \(macOS 14\.2, \*\)\) return true;/);
  assert.match(os, /getOperatingSystemType\(\) >= juce::SystemStats::Windows11/);
  for (const key of ['APP needs macOS 14.2 or later.', 'APP needs Windows 11.']) {
    assert.match(os, new RegExp('tr \\("' + key.replace(/\./g, '\\.') + '"\\)'));
    const row = catalog.split('\n').find(line => line.includes('"' + key + '"'));
    const japanese = row?.match(/u8"([^"]+)"/)?.[1];
    assert.ok(japanese && japanese.length <= 24, key);
  }
  // On an older OS the unavailable face keeps only the reason: choosing again cannot help.
  assert.match(entry, /if \(! app_compare::appCaptureOsSupported\(\) \|\| \(why != Reason::closed[\s\S]*?\)\) return message \(app.getTooltip\(\)\);/);
  // The OS check only explains a failure; it never blocks a capture attempt.
  const uses = entry.split('\n').filter(line => line.includes('appCaptureOsSupported'));
  assert.equal(uses.length, 5);
  assert.ok(uses.every(line => !/setEnabled|request|onClick|Action::/.test(line)));
});

test('only the current verified choice auto-starts; its transient label is a tooltip', () => {
  const worker = post('PostHelperMacWorkerSession.h');
  assert.match(worker, /owner\.observeChoice\([\s\S]*postAppDisplayName\([\s\S]*verifyPostHelperMacSource\(channel, epoch, report\)\)\s*selectedName = label/);
  assert.match(post('PostAppDisplayName.mm'), /runningApplicationWithProcessIdentifier:pid[\s\S]*localizedName/);
  const owner = post('PostHelperMacProductOwner.h');
  assert.match(owner, /snapshot\.selectedPid > 1 && controlSessionAuthenticated\(snapshot\.generation\)\)\s*\{\s*snapshot\.selectedName = child->displayName/);
  assert.match(owner, /pollConfirmedChoice\(commands, route\)[\s\S]*phase == Phase::ready\)[\s\S]*commands\.request\(PostAppAction::start, lastEpoch, PostHelperBundleAdmission::verified\)/);
  const entry = read('src/HyphaReferenceAppEntry.h');
  assert.match(entry, /state\.selectedName\.data\(\)[\s\S]*name\.isNotEmpty\(\) \? name[\s\S]*app\.setTooltip \(explanation\(\)\)/);
  assert.doesNotMatch(entry, /readyMessage|reference-app-start|reference-app-stop/);
  assert.match(entry, /state\.hearingApp \|\| matching\(\)[\s\S]*Action::listenA[\s\S]*state\.matchPaused[\s\S]*Action::listenApp/);
  assert.match(entry, /if \(! state\.twoMix\) return hypha::i18n::tr \("Compare whole songs with APP. Use POST in 2MIX."\)/);
  assert.match(read('src/HyphaJapaneseObservatory.cpp'), /"Compare whole songs with APP. Use POST in 2MIX.", u8"APP は曲全体と比べます。2MIX の POST で使ってください"/);
  assert.match(entry, /s\.phase == Phase::unavailable;[\s\S]*failure \? "!"/);
});

test('a pending return proof survives side selection and also guards a source change', () => {
  const control = read('src/PluginProcessorPostApp.cpp');
  const side = control.indexOf('if (action == Action::listenA || action == Action::listenApp) return result;');
  const publish = control.indexOf('postAppReturnRequested.store(');
  assert.ok(side > 0 && side < publish);
  assert.doesNotMatch(control.slice(0, side), /postAppReturnAfterCallback\.store/);
  assert.match(control, /if \(action == Action::change && ! before\.generation\)\s+return Result::busy/);
  assert.match(control, /const bool returning = [\s\S]*PostAppAction::returnToA[\s\S]*PostAppAction::stop[\s\S]*PostAppAction::change;[\s\S]*postAppReturnRequested\.store\(returning \? before\.generation : 0/);
  const entry = read('src/HyphaReferenceAppEntry.h');
  assert.match(entry, /state\.phase == Phase::recovering && ! state\.aOutputConfirmed\) return true;/);
});

test('after a successful selection the hidden picker keeps servicing Start and Close', () => {
  assert.match(helper('HelperProductChooserOwner.h'), /s.reported = s.selection.reportSelection/);
  const receiver = helper('HelperProductAppReceiver.h');
  assert.match(receiver, /while \(hiddenAfterChoice \|\| window.isVisible\)[\s\S]*! hiddenAfterChoice && ! window.isVisible[\s\S]*lifetime.service\(\)[\s\S]*lifetime.selectionReported\(\)[\s\S]*hiddenAfterChoice = true;\s*hidePicker\(\);/);
  assert.match(receiver, /const auto hidePicker = \[&\] \{[\s\S]*\[window orderOut:nil\];/);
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

test('leaving REFERENCE is not a DAW press, reconfiguration or TRACK', () => {
  const editor = read('src/PluginEditorReference.cpp');
  assert.doesNotMatch(editor + read('src/HyphaReferenceAppEntry.h'), /onLeave/);
  assert.match(editor, /onSelectA =[^\n]*processorRef\.selectReferenceA\(\)/);
  assert.match(read('src/PluginEditorNavigation.cpp'), /domain != hypha::observatory::Domain::reference\)[\s\S]*processorRef\.selectReferenceA \(false\)/);
  assert.match(read('src/ReferenceTargetProcessorApi.h'), /selectReferenceA \(bool returnApp = true\)/);
  assert.match(read('src/PluginProcessorReference.cpp'), /if \(returnApp\) \(void\) requestPostAppAction \(hypha::app_compare::PostAppAction::listenA\)/);
  assert.match(read('src/PluginProcessorFormat.cpp'), /selectReferenceA\(\);/);
  assert.match(read('src/PluginProcessorDisplayState.cpp'), /appRefOutput\.chooseApp \(false\);\s*appRefOutput\.returnForTrack\(\)/);
});
