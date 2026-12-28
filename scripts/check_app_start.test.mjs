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

test('Windows replacement failures report a reason without changing the current route', () => {
  const owner = read('src/app_compare/PostAppWinProductOwner.h');
  const preview = owner.slice(owner.indexOf('void advanceReplacement()'), owner.indexOf('Request beginChoice'));
  assert.match(preview, /! preview->offer.matches \(currentReplacement\(\)\)[\s\S]*preview.reset\(\);\s*return;/);
  assert.match(preview, /preview->list != WinListState::ready\)\s*return rejectReplacement \(PostAppReplacementOffer::failure \(preview->list\)\);/);
  assert.match(preview, /if \(! row\) return rejectReplacement \(Reason::none\);[\s\S]*! winCurrentSource \(preview->rows\[\*row\]\)\) return listReplacementAgainAfterDeparture\(\);/);
  assert.match(preview, /if \(request \(PostAppAction::change\) == Request::accepted\)\s*\{\s*route.chooseDifferentApp\(\);[\s\S]*committedChoice.emplace/);
  assert.match(owner, /verifyForChange\s*&& beginChoice \(std::move \(chosen\)\) != Request::accepted\)\s*rejectReplacement \(Reason::startFailure\)/);
  assert.match(owner, /Clock::now\(\) < noticeUntil && ! retiring\) state.replacementFailure = notice/);
  assert.match(read('src/app_compare/PostHelperRefCommands.h'), /choice = evidence;[\s\S]*if \(awaitingAEpoch < epoch\) awaitingAEpoch = 0;\s*return apply\(epoch, Event::sourceChosen\);/);
});

test('session changes survive mixed volume and are independent of inverse-gain admission', () => {
  const worker = read('src/app_compare/PostAppWinDirectWorker.cpp.inc');
  const events = read('src/app_compare/PostAppWinDirectSessions.cpp.inc');
  assert.match(events, /if \(! context \|\| ! IsEqualGUID \(\*context, ours\)\)\s*\{[\s\S]*if \(value != previous\) external.store \(true\);\s*if \(changes && external.load\(\)\) slider.observe \(value, \*changes\);/);
  assert.match(worker, /lease.relinquished = userMoved = rewrite = true;\s*lease.events->external.store \(true\);\s*bridge.handedOff.store \(true\);/);
  assert.match(worker, /events->changes = bridge.userChanges/);
  assert.match(worker, /previous = lease.events->slider.beforeRead\(\);[\s\S]*lease.target.read \(current\)[\s\S]*if \(lease.relinquished\)\s*lease.events->slider.readback \(previous, current.level, \*bridge.userChanges\);\s*allReleased &= lease.relinquished;\s*if \(current.mute/);
  assert.match(post('PostAppWinDirectPolicy.h'), /state.compare_exchange_strong \(previous, stamped \(value\)\)/);
  assert.match(worker, /if \(valid && ! watch.scope->changed.load\(\) && token == bridge.revision->load\(\)\)\s*\{\s*bridge.publish \(common, token\)/);
  assert.doesNotMatch(worker, /userChanges.fetch_add/);
  const processor = read('src/PluginProcessorPostApp.cpp');
  assert.match(processor, /requestExistingMatch [^\n]+return Result::busy;\s*directLevelHistory.accepted \(current, factsAtPress\)/);
  assert.match(processor, /publication == appRefOutput.matchFactsRevision\(\)[\s\S]*directLevelHistory.present/);
  assert.doesNotMatch(processor, /directLevelWindow = .*1, 2, 3/);
});

test('only a typed refusal reports permissions, never EOF, a timeout or silent PCM', () => {
  const tap = helper('SelectedProcessTap.mm');
  assert.match(tap, /status == kAudioDevicePermissionsError \? StartResult::permissionDenied/);
  const worker = post('PostHelperMacWorkerSession.h');
  assert.match(worker, /got == 0\) return unavailable\(Event::helperClosed\)/);
  assert.match(worker, /completedAt >= nativeReadyFrameDeadline\)\s*return timedOutNative\("native-ready-late"\)/);
  assert.match(post('PostHelperMacWorkerPrivate.h'), /noteAppDeadline\(stage\);\s*return unavailable\(Event::timedOut\)/);
  assert.match(worker, /case NativeRefusal::permission: return unavailable\(Event::permissionDenied\)/);
  assert.match(worker, /readPostHelperNativeReady[\s\S]*verifyRunningPostHelper[\s\S]*verifyPostHelperMacSource[\s\S]*nativeReadyReceipt = receipt/);
  assert.doesNotMatch(tap, /protectedAudio|protectedSource/);
});

test('each terminal APP error has its own short Japanese explanation', () => {
  const entry = read('src/HyphaReferenceAppEntry.h');
  const catalog = read('src/HyphaJapaneseReference.cpp') + '\n' + read('src/HyphaJapaneseAppReasonEntries.h');
  assert.ok(read('src/HyphaJapaneseReference.cpp').includes('#include "HyphaJapaneseAppReasonEntries.h"'));
  const paint = read('src/HyphaReferenceAppEntryPaint.h');
  const messages = new Set();
  for (const reason of ['permission', 'closed', 'helperExited', 'deadline', 'protectedAudio',
                        'captureUnavailable', 'owner', 'startFailure', 'level', 'noSignal']) {
    const key = paint.match(new RegExp('case Reason::'+reason+': return "([^"]+)";'))?.[1];
    assert.ok(entry.includes('case Reason::'+reason+':'),reason+' detail');
    assert.ok(key, reason);
    const row = catalog.split('\n').find(line => line.includes('"' + key + '"'));
    const japanese = row?.match(/u8"([^"]+)"/)?.[1];
    assert.ok(japanese && japanese.length <= 24, reason);
    messages.add(japanese);
  }
  assert.equal(messages.size, 10);
  assert.match(paint,/line \(g, reasonHeading, block\.removeFromTop/);
  assert.match(entry, /case Reason::none:[\s\S]*break;[\s\S]*if \(state.phase == Phase::idle\)[\s\S]*"Press APP to choose an app\. Then follow the prompts\. Audio is not saved\."/);
  assert.match(catalog, /"Press APP to choose an app\. Then follow the prompts\. Audio is not saved\.", u8"/);
});

test('an APP failure on an OS older than APP needs says which OS, not only that it failed', () => {
  // The plug-in installs on macOS 12 and Windows 10, but APP needs macOS 14.2
  // process taps or Windows process loopback (Build 20348, Windows 11).
  const entry = read('src/HyphaReferenceAppEntry.h');
  const os = read('src/app_compare/AppCompareOsSupport.h');
  const catalog = read('src/HyphaJapaneseReference.cpp');
  for (const reason of ['helperExited', 'deadline', 'startFailure', 'captureUnavailable']) {
    const branch=entry.split('case Reason::'+reason+':')[1].split('case Reason::')[0];
    assert.match(branch,/if \(! app_compare::appCaptureOsSupported\(\)\) return app_compare::appCaptureOsReason\(\);/);
  }
  // The host's SDK must not decide it: REAPER (SDK 10.12) sees macOS 10.16 through
  // __builtin_available and kern.osproductversion, so the kernel release is read.
  assert.match(os, /sysctlbyname \("kern\.osrelease", release, &size, nullptr, 0\)/);
  assert.match(os, /return major > 23 \|\| \(major == 23 && minor >= 2\);/);
  const osCode = os.split('inline bool appCaptureOsSupported')[1].split('inline juce::String')[0].replace(/\/\/.*$/gm, '');
  assert.doesNotMatch(osCode, /__builtin_available|osproductversion/);
  assert.match(os, /getOperatingSystemType\(\) >= juce::SystemStats::Windows11/);
  for (const key of ['APP needs macOS 14.2 or later.', 'APP needs Windows 11.']) {
    assert.match(os, new RegExp('tr \\("' + key.replace(/\./g, '\\.') + '"\\)'));
    const row = catalog.split('\n').find(line => line.includes('"' + key + '"'));
    const japanese = row?.match(/u8"([^"]+)"/)?.[1];
    assert.ok(japanese && japanese.length <= 24, key);
  }
  // On an older OS the unavailable face keeps only the reason: choosing again cannot help.
  const paint = read('src/HyphaReferenceAppEntryPaint.h');
  assert.match(paint,/if \(! app_compare::appCaptureOsSupported\(\)\) return message \(app\.getTooltip\(\)\);/);
  // The OS check only explains a failure; it never blocks a capture attempt.
  const uses = (entry+'\n'+paint).split('\n').filter(line => line.includes('appCaptureOsSupported'));
  assert.equal(uses.length, 5);
  assert.ok(uses.every(line => !/setEnabled|request|onClick|Action::/.test(line)));
});

test('only the current verified choice auto-starts; its transient label is a tooltip', () => {
  const worker = post('PostHelperMacWorkerSession.h') + post('PostHelperMacWorkerPrivate.h');
  assert.match(worker, /owner\.observeChoice\([\s\S]*verifyPostHelperMacSource\(channel, epoch, report\)\) return false;[\s\S]*selectedName = report\.displayName/);
  assert.match(post('PostAppDisplayName.mm'), /runningApplicationWithProcessIdentifier:pid[\s\S]*localizedName/);
  const owner = post('PostHelperMacProductOwner.h');
  assert.match(owner, /if \(child && snapshot\.selectedPid > 1\)\s*snapshot\.selectedName = child->displayNameFor\(snapshot\.generation,snapshot\.selectedPid\)/);
  assert.match(owner, /pollConfirmedChoice\(commands, route\)[\s\S]*phase == Phase::ready\)[\s\S]*commands\.request\(PostAppAction::start, lastEpoch, PostHelperBundleAdmission::verified\)/);
  const entry = read('src/HyphaReferenceAppEntry.h');
  assert.match(entry, /oneLineAppDisplayName \(state\.selectedName\)[\s\S]*name\.isNotEmpty\(\) \? name[\s\S]*appDetail = returnCopy != nullptr \? i18n::tr \(returnCopy\) : explanation\(\)[\s\S]*app\.setTooltip \(appDetail\)/);
  assert.doesNotMatch(entry, /readyMessage|reference-app-start|reference-app-stop/);
  assert.match(entry, /if \(offersDaw\(\)\) send \(Action::listenA\);[\s\S]*daw\.setEnabled \(offersDaw\(\)\);/);
  assert.match(read('src/HyphaReferenceAppEntryDimensionsPart.h'), /return matching\(\) \|\| state\.rematchQueued \|\| state\.rematchMeasuring\s*\|\| \(state\.matchPercent == 100 && state\.generation != 0 && \(state\.hearingApp \|\| state\.appChosen\)\);/);
  assert.match(entry, /if \(const auto offer = app_compare::appSideOffer \(state\)\) send \(\*offer\);/);
  assert.match(post('PostHelperRefControl.h'), /view\.phase == Phase::matching && view\.matchPaused\) return PostAppAction::listenApp;/);
  assert.match(entry, /if \(! state\.twoMix\) return hypha::i18n::tr \(appNeedsTwoMixReason\)/);
  assert.match(read('src/HyphaJapaneseReferenceGuide.cpp'), /"APP works in 2MIX \/ Choose 2MIX above", u8"APPは2MIXで使用 ／ 上の2MIXを選択"/);
  assert.match(entry, /#include "HyphaReferenceAppButtonText\.h"/);
  const caption = read('src/HyphaReferenceAppButtonText.h');
  assert.match(caption, /failure = side == 1 && ! locked && state\.phase == Phase::unavailable;/);
  assert.match(caption, /warning = failure && \(state\.reason == Reason::permission \|\| state\.reason == Reason::protectedAudio\);[\s\S]*: failure\s*\? juce::String \(warning \? "!" : "APP"\)/);
});

test('a pending return proof survives side selection and also guards a source change', () => {
  const control = read('src/PluginProcessorPostApp.cpp');
  const side = control.indexOf('if (action == Action::listenA || action == Action::listenApp) return result;');
  const publish = control.indexOf('bindPostAppReturn (returning');
  assert.ok(side > 0 && side < publish);
  assert.doesNotMatch(control.slice(0, side), /postAppReturnAfterCallback\.store|postAppReturnRequested\.store|bindPostAppReturn/);
  assert.match(control, /if \(action == Action::change && ! before\.generation\)\s+return Result::busy/);
  assert.match(control, /const bool returning = [\s\S]*PostAppAction::returnToA[\s\S]*PostAppAction::stop[\s\S]*PostAppAction::change;[\s\S]*bindPostAppReturn \(returning \? before\.generation : 0\);/);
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
  // The receiver is armed at the DAW rate; helper packets are still judged at
  // the admitted native rate and converted on the worker (12-21 APP 0%).
  const macSession = post('PostHelperMacWorkerSession.h');
  assert.match(macSession, /route.armQuiescent\(armedFormat, epoch, true, hostFormatGeneration\)/);
  // An unsupported DAW rate is named; a known rate is converted; the owner
  // waits while the rate is unknown (mid-prepare) instead of arming at 0.
  assert.match(macSession, /if \(format.rateHz && hostRateHz && hostRateHz != format.rateHz\)\s*\{\s*if \(! PostAppRateConverter::supportedRate\(hostRateHz\)\)\s*\{\s*failure = Event::unsupportedHostRate;\s*return false;/);
  assert.match(macSession, /armedFormat.rateHz = hostRateHz;[\s\S]*approvedIngress.emplace\(format\);[\s\S]*armedHostGeneration = hostFormatGeneration;/);
  assert.match(macSession, /if \(hostRateHz != armedHostRate \|\| hostFormatGeneration != armedHostGeneration\)\s*\{\s*failure = Event::hostRateChanged;\s*retire\(route\);/);
  assert.match(post('PostHelperMacProductOwner.h'), /if \(! facts.receiverQuiescent \|\| facts.hostRateHz == 0\) return;/);
  assert.match(output, /audioReader\.assemble[\s\S]*matchQueue->copy[\s\S]*attenuation < 0\.0f \|\| ! audition\) return noOutput\(\);[\s\S]*beforeOutput\(\)/);
  const callback = output.slice(output.indexOf('bool renderApp ('), output.indexOf('static std::uint64_t readClock'))
    + post('AppCompareRefSwitch.h');
  assert.ok(callback.includes('monitor.inspect') && callback.includes('fade.apply'));
  assert.doesNotMatch(callback, /planMatch|publishMatch|new |\.push_back|std::mutex|sleep_for/);
  assert.match(post('PostAppMatch.h'), /planMatch\(a\.facts\(\), e\.facts\(\), epoch\);\s*if \(! admissiblePlan\(plan, epoch\)\) return;\s*if \(! route\.publishMatch\(plan, press\)\) \{ goBeside\(\); return; \}/);
  assert.match(post('PostHelperMacProductOwner.h'), /admitObservedAudio[\s\S]*serviceMatch\(\)[\s\S]*observeAudibleCallback/);
  assert.match(read('src/PluginProcessorAudition.cpp'), /clock_gettime_nsec_np \(CLOCK_UPTIME_RAW\)/);
  assert.match(helper('HelperProductTapAudioOwner.h'), /turn < catchUpFrames;[\s\S]*sendOne\(authorized\)/);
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

// Empty inventory and failed enumeration must not share the no-app notice.
test('Windows distinguishes enumeration failure from an empty app picker', () => {
  const list = read('src/app_compare/PostAppWinRunningApps.cpp.inc');
  const owner = read('src/app_compare/PostAppWinProductOwner.h');
  assert.match(list, /complete = EnumWindows/);
  const completed = read('src/app_compare/WinCompletedAppList.h');
  assert.match(read('src/app_compare/PostAppWinPickerMenu.h'),/fetchCompletedWinAppList \(sources, winActiveAppSources\)/);
  assert.match(owner,/startListing\(\);/);
  assert.match(completed,/auto fresh = fetch \(nativeComplete\);[\s\S]*! nativeComplete[\s\S]*return WinListState::failed;[\s\S]*result\.swap \(fresh\);[\s\S]*result\.empty\(\) \? WinListState::empty : WinListState::ready/);
  assert.match(owner,/if \(listingState == WinListState::failed\) \{ fail \(Event::appListFailed\); return false; \}[\s\S]*listingState == WinListState::empty\) \{ fail \(Event::noEligibleAppListed\); return false; \}/);
});

test('Mac keeps the running comparison while another app is chosen beside it', () => {
  const owner = post('PostHelperMacProductOwner.h');
  assert.match(owner, /replacement\.intercept\(action, commands,\s*controlSessionAuthenticated\(lastEpoch\), candidate/);
  assert.match(owner, /replacement\.commit\(commands, \*this, lastEpoch\);\s*if \(! child\)\s*replacement\.adopt\(commands, \*this\);/);
  assert.match(owner, /replacement\.cancel\(\);[\s\S]*return ! replacement\.occupied\(\);/);
  const processor = read('src/PluginProcessorPostApp.cpp');
  const kept = processor.indexOf('keepsComparisonDuringMacChoice (before))');
  assert.ok(kept > 0 && kept < processor.indexOf('appRefOutput.chooseDifferentApp()'));
  const replacement = post('PostHelperSourceReplacement.h');
  const open = replacement.slice(replacement.indexOf('bool intercept('), replacement.indexOf('void service('));
  assert.doesNotMatch(open, /route\.stop|route\.select|observeChoiceCancelled/);
  assert.match(replacement, /std::async\(std::launch::async, launch, next\)/);
});

test('every Mac wait that ends a comparison names its stage where it can be read later', () => {
  const session = post('PostHelperMacWorkerSession.h');
  assert.doesNotMatch(session, /return unavailable\(Event::timedOut\)/);
  assert.doesNotMatch(post('PostHelperMacAudioPump.h'), /Event::timedOut(?![^;]*")/);
  assert.match(post('PostHelperMacProductOwner.h'), /C::Event::timedOut\);\s+noteAppDeadline\("host-stopped-after-heard"\)/);
  assert.match(post('PostHelperDeadlineNote.h'), /os_log \(OS_LOG_DEFAULT, "Hypha APP deadline stage=%\{public\}s", stage\)/);
});
