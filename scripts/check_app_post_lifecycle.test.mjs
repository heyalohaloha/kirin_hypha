import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';

const source = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperLifecycle.h', import.meta.url), 'utf8');
const rows = [...source.matchAll(/\{Phase::(\w+), Event::(\w+), Phase::(\w+), (\w+)\}/g)];
const cases = [...source.matchAll(/case Event::(\w+):\s+return finish\(Reason::(\w+)\);/g)];
const retire = new Map(cases.map(([, event, reason]) => [event, reason]));
const table = new Map(rows.map(([, from, event, to, action]) => [[from, event].join(':'), { to, action }]));

function session() {
  let lastEpoch = 0;
  let phase = 'idle';
  return (epoch, event) => {
    if (event === 'startVerified') {
      if (phase !== 'idle' || epoch === 0 || epoch <= lastEpoch) return { phase };
      lastEpoch = epoch;
    } else if (!lastEpoch || epoch !== lastEpoch) return { phase };

    if (phase !== 'retiring' && phase !== 'idle' && retire.has(event)) {
      phase = 'retiring';
      return { phase, action: 'restoreA|retire', reason: retire.get(event) };
    }
    const transition = table.get([phase, event].join(':'));
    if (!transition) return { phase };
    phase = transition.to;
    return { phase, action: transition.action };
  };
}
const start = (send, epoch = 1) => send(epoch, 'startVerified');
const listening = send => {
  start(send);
  send(1, 'helloVerified');
  send(1, 'sourceChosen');
  send(1, 'startChosen');
  send(1, 'audioReady');
  send(1, 'outputObserved');
};

test('only verified launch on a fresh lifetime requests one helper', () => {
  assert.match(source, /phase != Phase::idle \|\| epoch == 0 \|\| epoch <= lastEpoch/);
  const send = session();
  assert.deepEqual(start(send, 0), { phase: 'idle' });
  assert.deepEqual(start(send), { phase: 'starting', action: 'launch' });
  assert.deepEqual(start(send, 2), { phase: 'starting' });
});
test('helper hello, selected source and audible-ready are separate, in-order decisions', () => {
  assert.equal(table.size, rows.length);
  assert.deepEqual(rows.filter(row => row[4] === 'allowE').map(row => row.slice(1, 4)), [['preparing', 'audioReady', 'armed']]);
  const send = session();
  start(send);
  assert.deepEqual(send(1, 'audioReady'), { phase: 'starting' });
  assert.deepEqual(send(1, 'helloVerified'), { phase: 'choosing', action: 'choose' });
  assert.deepEqual(send(1, 'sourceChosen'), { phase: 'ready', action: 'noAction' });
  assert.deepEqual(send(1, 'audioReady'), { phase: 'ready' });
  assert.deepEqual(send(1, 'startChosen'), { phase: 'preparing', action: 'prepare' });
  assert.deepEqual(send(1, 'outputObserved'), { phase: 'preparing' });
  assert.deepEqual(send(1, 'audioReady'), { phase: 'armed', action: 'allowE' });
  assert.deepEqual(send(1, 'outputObserved'), { phase: 'listening', action: 'noAction' });
});
test('stop restores A and disallows new launch before retirement completes', () => {
  assert.match(source, /return \{phase, restoreA \| retire, reason\};/);
  const send = session();
  listening(send);
  assert.deepEqual(send(1, 'stop'), { phase: 'retiring', action: 'restoreA|retire', reason: 'stopped' });
  assert.deepEqual(start(send, 2), { phase: 'retiring' });
  send(1, 'quiescent');
  assert.deepEqual(start(send, 1), { phase: 'idle' });
  assert.deepEqual(start(send, 2), { phase: 'starting', action: 'launch' });
});
test('confirmed permission rejection and unclassified launch failure are not interchangeable', () => {
  for (const [event, reason] of [['permissionDenied', 'permission'], ['launchFailed', 'startFailure'], ['timedOut', 'deadline']]) {
    const send = session();
    start(send);
    assert.deepEqual(send(1, event), { phase: 'retiring', action: 'restoreA|retire', reason });
    assert.deepEqual(send(1, 'audioReady'), { phase: 'retiring' });
  }
});
test('helper close, expired endpoint and callbacks from a stale lifetime cannot expose E', () => {
  assert.match(source, /lastEpoch == 0 \|\| epoch != lastEpoch/);
  for (const [event, reason] of [['sourceClosed', 'closed'], ['helperClosed', 'helperExited'], ['protectedSource', 'protectedAudio'], ['ownerLost', 'owner'], ['returnRequested', 'returned']]) {
    const send = session();
    listening(send);
    assert.deepEqual(send(2, event), { phase: 'listening' });
    assert.deepEqual(send(1, event), { phase: 'retiring', action: 'restoreA|retire', reason });
    assert.deepEqual(send(1, 'audioReady'), { phase: 'retiring' });
  }
});

test('the REF adapter never describes an armed route as already audible', () => {
  const ref = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperRefControl.h', import.meta.url), 'utf8');
  assert.match(ref, /enum class PostAppAction \{ choose, start, change, returnToA, stop, listenA, listenApp \}/);
  assert.match(ref, /Phase phase = Phase::hidden/);
  assert.match(ref, /bool aOutputConfirmed = false/);
  assert.match(ref, /Control::Phase::armed: return Phase::matching/);
  assert.match(ref, /Control::Phase::listening: return Phase::listening/);
  assert.match(ref, /Control::Phase::retiring: return Phase::recovering/);
});

test('POST admits only the fixed installer bundle with verified identity, version and code', () => {
  const product = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperProductBundle.h', import.meta.url), 'utf8');
  assert.match(product, /"\/Library\/Application Support\/Kirin Hypha\/APP\/HyphaAppHelper\.app"/);
  assert.match(product, /"com\.kirinmastering\.hypha\.apphelper"/);
  assert.match(product, /postHelperExecutableName = "HyphaAppHelper"/);
  const checks = [
    /if \(! evidence.present\)\s*return Admission::missing;/,
    /! evidence.ownerVerifiedPathWithoutLinks \|\| evidence.canonicalBundlePath != postHelperBundlePath/,
    /evidence.verifiedBundleId != postHelperBundleId \|\| evidence.executableName != postHelperExecutableName/,
    /expectedProductVersion.empty\(\) \|\| evidence.bundleVersion != expectedProductVersion/,
    /if \(! evidence.ownerVerifiedProductCode\)\s*return Admission::unverifiedCode;/,
  ];
  let previous = -1;
  for (const check of checks) {
    const position = product.search(check);
    assert.ok(position > previous, check.source);
    previous = position;
  }
  assert.equal([...product.matchAll(/return Admission::verified;/g)].length, 1);
  assert.ok(product.indexOf('return Admission::verified;') > previous);
});

test('REF commands admit a fresh verified choose and fence Change to actual retirement', () => {
  const bind = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperRefCommands.h', import.meta.url), 'utf8');
  assert.match(bind, /case PostAppAction::choose:\s+if \(outcome.phase != Phase::idle\)/);
  assert.match(bind, /bundle != PostHelperBundleAdmission::verified\)\s*return ignored\(Request::unavailable\)/);
  assert.match(bind, /case PostAppAction::start:\s*if \(outcome.phase != Phase::ready\)/);
  assert.match(bind, /changePending = true;\s*return apply\(currentEpoch, Event::returnRequested\)/);
  assert.match(bind, /changePending && event == Event::quiescent && outcome.phase == Phase::idle/);
  assert.match(bind, /case Event::ownerLost: changePending = false/);
  assert.match(bind, /case PostAppAction::stop:\s*changePending = false/);
  assert.match(bind, /epoch != 0 && epoch == currentEpoch/);
  assert.match(bind, /currentEpoch, false\};/);
  assert.match(bind, /audiblePhase == Phase::listening && \(! hostHeartbeatLive/);
  assert.match(bind, /currentEpoch == 0 \|\| callbackOutputEpoch != currentEpoch\)\)/);
  assert.match(bind, /audiblePhase = Phase::armed/);
  assert.doesNotMatch(bind, /launchApplication|socket\(|CoreAudio/);
});

test('actual E observation follows the output write and every refused owned callback clears it', () => {
  const render = readFileSync(new URL('../juce_shell/src/app_compare/AppCompareRefOutput.h', import.meta.url), 'utf8');
  const block = render.slice(render.indexOf('bool render ('), render.indexOf('private:'));
  const acquiredAt = block.indexOf('const auto revision');
  assert.ok(acquiredAt > 0);
  const beforeOwnership = block.slice(0, acquiredAt);
  assert.match(beforeOwnership, /if \(! armed\(\)\) return false;\s*const EndpointAccess access \(endpointBusy\);\s*if \(! access.owns \|\| ! armed\(\)\) return false;/);
  assert.equal((beforeOwnership.match(/return false;/g) || []).length, 2);
  assert.doesNotMatch(beforeOwnership, /noteOutput|noOutput|audioReader/);
  const owned = block.slice(acquiredAt);
  assert.equal((owned.match(/return noOutput\(\)/g) || []).length, 4);
  assert.doesNotMatch(owned, /return false;/);
  assert.match(render, /observedOutputEpoch\(\) const noexcept\s*\{\s*if \(! armed\(\)[\s\S]*?return 0;/);
  assert.match(render, /readerFenced\(\) const noexcept\s*\{ return ! armed\(\) && ! endpointBusy.load/);
  const writeAt = owned.indexOf('out[ch][i] =');
  assert.ok(writeAt >= 0 && owned.indexOf('noteOutput (epoch);') > writeAt);
  assert.match(block, /noteOutput \(epoch\);[\s\S]*?observedRevision.store \(revision, std::memory_order_release\);\s+return true;/);
  assert.match(render, /bool noOutput\(\) noexcept \{ noteOutput \(0\); return false; \}/);
  assert.match(render, /outputEpoch.store \(0, std::memory_order_release\);/);
  assert.match(render, /std::atomic<std::uint64_t>::is_always_lock_free/);
});

test('installed Mac inspection rejects links, writable package objects and missing release requirements', () => {
  const mac = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperMacBundleInspection.cpp', import.meta.url), 'utf8');
  assert.match(mac, /st_uid == 0/);
  assert.match(mac, /S_IWGRP \| S_IWOTH/);
  assert.equal((mac.match(/O_NOFOLLOW/g) || []).length, 5);
  assert.match(mac, /O_NOFOLLOW_ANY/);
  const release = readFileSync(new URL('./ls_release/aax_bundle_verify.mjs', import.meta.url), 'utf8');
  const teamId = release.match(/AAX_APPLE_TEAM_ID = '([A-Z0-9]+)'/)?.[1];
  assert.ok(teamId);
  assert.ok(mac.includes(teamId));
  assert.match(mac, /anchor apple generic and identifier/);
  assert.match(mac, /SecRequirementCreateWithString[\s\S]*?&& requirement\.value/);
  assert.match(mac, /SecStaticCodeCheckValidity[\s\S]*?kSecCSStrictValidate \| kSecCSCheckAllArchitectures/);
  assert.match(mac, /CFBundleShortVersionString/);
  assert.ok(mac.indexOf('SecStaticCodeCheckValidity') < mac.indexOf('SecCodeCopySigningInformation'));
  assert.match(mac, /kSecCodeInfoPList/);
  assert.match(mac, /kSecCodeInfoIdentifier/);
  assert.doesNotMatch(mac, /CFBundleGetInfoDictionary|getenv|posix_spawn|system\(|TCC|AudioDeviceStart/);
});

test('running helper admission proves the expected child before and after checking live code', () => {
  const mac = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperMacBundleInspection.cpp', import.meta.url), 'utf8');
  assert.match(mac, /pbi_ppid != static_cast<std::uint32_t>\(::getpid\(\)\)/);
  assert.match(mac, /pbi_uid != ::geteuid\(\)/);
  assert.match(mac, /expected.birthSeconds == observed.birthSeconds && expected.birthMicros == observed.birthMicros/);
  const running = mac.slice(mac.indexOf('bool verifyRunningPostHelper'));
  const lookup = 'sameChild(expectedChild, readPostHelperSpawnIdentity(expectedChild.pid))';
  assert.notEqual(running.indexOf(lookup), running.lastIndexOf(lookup));
  assert.ok(running.indexOf(lookup) < running.indexOf('SecCodeCheckValidity'));
  assert.ok(running.lastIndexOf(lookup) > running.indexOf('SecCodeCheckValidity'));
  assert.match(running, /kSecGuestAttributePid/);
  assert.match(running, /! makeProductRequirement\(requirement\)/);
});


test('native Mac inspection is compiled only in the existing Apple POST APP branch', () => {
  const cmake = readFileSync(new URL('../juce_shell/CMakeLists.txt', import.meta.url), 'utf8');
  assert.equal((cmake.match(/PostHelperMacBundleInspection\.cpp/g) || []).length, 1);
  assert.match(cmake, /KIRIN_HYPHA_PRE_DISPLAY=0\)\s+if\(KIRIN_HYPHA_APP_REF_TRIAL\)[\s\S]*?if\(APPLE\)\s+target_sources\(\$\{TARGET\} PRIVATE src\/app_compare\/PostHelperMacBundleInspection\.cpp\s+src\/app_compare\/PostHelperMacLaunch\.cpp\s+src\/app_compare\/PostHelperMacActivation\.mm\)/);
  assert.match(cmake, /"-framework CoreFoundation" "-framework Security"/);
});

test('a private product hello is exact, generation-bound and never substitutes for child verification', () => {
  const hello = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperPrivateHello.h', import.meta.url), 'utf8');
  assert.match(hello, /postHelperHelloBytes = 32/);
  assert.equal((hello.match(/count != postHelperHelloBytes/g) || []).length, 2);
  assert.match(hello, /hello\.epoch != 0 && \(hello\.challengeLow \| hello\.challengeHigh\) != 0/);
  assert.match(hello, /return ownerVerifiedRunningChild &&/);
  for (const key of ['epoch', 'challengeLow', 'challengeHigh'])
    assert.match(hello, new RegExp('offer\\.' + key + ' == reply\\.' + key));
  assert.doesNotMatch(hello, /recv\(|send\(|connect\(|listen\(/);
});

test('Mac worker launch rejects old QA bundles and does not report connection or audible success', () => {
  const launch = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperMacLaunch.cpp', import.meta.url), 'utf8');
  const mac = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperMacBundleInspection.cpp', import.meta.url), 'utf8');
  assert.match(mac, /KirinHyphaProductControlProtocol/);
  assert.match(mac, /versionNumber != 1\)\s+return Admission::missingProductProtocol/);
  assert.match(launch, /ownerDecision.actions != PostHelperLifecycle::launch/);
  assert.ok(launch.indexOf('inspectPostHelperMacBundle') < launch.indexOf('::posix_spawn('));
  assert.match(launch, /socketpair\(AF_UNIX, SOCK_STREAM/);
  assert.match(launch, /POSIX_SPAWN_CLOEXEC_DEFAULT/);
  assert.match(launch, /environment\[\] \{nullptr\}/);
  assert.match(launch, /spawnedNotAdmitted/);
  assert.doesNotMatch(launch, /--isolate-qa-source|posix_spawnp|::kill\(|activateIgnoringOtherApps/);
});

test('child bootstrap replies only on private pipe, is bounded, and does not capture', () => {
  const helper = readFileSync(new URL('../juce_shell/tools/app_compare_mac/HelperProductBootstrap.h', import.meta.url), 'utf8');
  assert.match(helper, /argc == 3/);
  assert.match(helper, /"--product-private-fd"/);
  assert.match(helper, /HelperLive::validEndpoint\(fd, parentPid\)/);
  assert.equal((helper.match(/::getppid\(\) != parentPid/g) || []).length, 2);
  assert.match(helper, /Clock::now\(\) \+ postHelperHelloTimeout/);
  const io = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperMacHelloIo.h', import.meta.url), 'utf8');
  assert.match(io, /std::chrono::milliseconds\(1500\)/);
  assert.match(io, /count <= 0/);
  assert.ok(helper.lastIndexOf('accepted = offer') > helper.lastIndexOf('exchangePostHelperHelloBytes'));
  assert.doesNotMatch(helper, /--source-pid|tap\.start|CoreAudio|activateIgnoringOtherApps/);
});


test('host admission reverifies the running child and uses a fresh OS challenge', () => {
  const launch = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperMacLaunch.cpp', import.meta.url), 'utf8');
  const fn = launch.slice(launch.indexOf('bool verifyPostHelperMacHello'));
  assert.match(fn, /launched.pid != child.pid/);
  assert.equal((fn.match(/verifyRunningPostHelper\(child\)/g) || []).length, 2);
  assert.match(fn, /arc4random_buf\(challenge.data\(\), sizeof\(challenge\)\)/);
  assert.match(fn, /admitPostHelperHello\(offer, reply, verifyRunningPostHelper\(child\)\)/);
});

test('the existing native helper smoke adds inactive framing fixtures without registering a new native case', () => {
  const main = readFileSync(new URL('../juce_shell/tools/app_compare_mac/HelperMain.mm', import.meta.url), 'utf8');
  const smoke = main.slice(main.indexOf('int syntheticSmoke()'), main.indexOf('@interface AppHelperDelegate'));
  assert.match(smoke, /matchProductBootstrapArguments\(3, wrongDescriptor\)/);
  assert.match(smoke, /helloBytes.size\(\) - 1, decoded/);
  assert.match(smoke, /admitPostHelperHello\(offer, decoded, false\)/);
  assert.match(smoke, /--decoded.epoch/);
  assert.doesNotMatch(main, /replyToProductBootstrap\(/);
});

test('retirement only closes the private channel and polls its own child', () => {
  const launch = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperMacLaunch.cpp', import.meta.url), 'utf8');
  const close = launch.slice(launch.indexOf('void closePostHelperMacChannel'));
  assert.match(close, /launched.fd = -1;\s+::close\(fd\)/);
  assert.match(close, /if \(launched.fd >= 3\)\s+return false/);
  assert.match(close, /::waitpid\(launched.pid, &status, WNOHANG\)/);
  assert.match(close, /errno == ECHILD/);
  assert.doesNotMatch(close, /::kill\(|waitpid\(-1/);
});

test('source, permit and actual E are three explicit proofs, not raw transport events', () => {
  const bind = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperRefCommands.h', import.meta.url), 'utf8');
  assert.match(bind, /! evidence.explicitPickerSelection \|\| ! evidence.verifiedSameUser/);
  assert.match(bind, /candidate.birthSeconds == choice.birthSeconds && candidate.birthMicros == choice.birthMicros/);
  assert.match(bind, /permission == CaptureAdmission::protectedAudio/);
  assert.match(bind, /permission != CaptureAdmission::userPermitted \|\| ! verifiedCurrentPacket/);
  assert.match(bind, /! isCurrent\(callbackOutputEpoch\) \|\| ! hostHeartbeatLive/);
  assert.match(bind, /event == Event::audioReady \|\| event == Event::outputObserved/);
});

test('the processor must disarm E before scheduling teardown for the owned generation', () => {
  const effects = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperEffectOrder.h', import.meta.url), 'utf8');
  assert.match(effects, /if \(epoch == 0\)\s+return false/);
  assert.match(effects, /Control::restoreA \| Control::retire\) && effect.phase == Phase::retiring/);
  assert.ok(effects.indexOf('owner.disarmE(epoch)') < effects.indexOf('owner.scheduleRetire(epoch)'));
  assert.match(effects, /Control::allowE && effect.phase == Phase::armed/);
  assert.match(effects, /owner.enableEForCurrentEpoch\(epoch\)/);
});

test('capture stop falls closed without inferring a protected source or denied permission', () => {
  const control = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperRefCommands.h', import.meta.url), 'utf8');
  const binding = control.slice(control.indexOf('Decision observeCaptureEnded'), control.indexOf('Decision observeAudioOutput'));
  assert.match(binding, /! isCurrent\(epoch\) \|\| ! sameSelectedSource\(proof\)/);
  assert.match(binding, /CaptureEnding::stoppedOrUnknown: return apply\(epoch, Event::captureUnavailable\)/);
  assert.match(binding, /CaptureEnding::permissionDenied: return apply\(epoch, Event::permissionDenied\)/);
  // B-10511: only the typed protectedAudio ending may name protectedSource; unknown endings stay captureUnavailable.
  assert.match(binding, /CaptureEnding::protectedAudio: return apply\(epoch, Event::protectedSource\)/);
  assert.equal((binding.match(/protectedSource/g) || []).length, 1);
  assert.doesNotMatch(binding, /allowE|audioReady/);
  const send = session();
  listening(send);
  assert.deepEqual(send(2, 'captureUnavailable'), { phase: 'listening' });
  assert.deepEqual(send(1, 'captureUnavailable'), {
    phase: 'retiring', action: 'restoreA|retire', reason: 'captureUnavailable'
  });
  assert.deepEqual(send(1, 'audioReady'), { phase: 'retiring' });
});

test('individual product picker requires a real row and a fresh same-user identity', () => {
  const picker = readFileSync(new URL('../juce_shell/tools/app_compare_mac/ProductPickerSelection.h', import.meta.url), 'utf8');
  assert.match(picker, /epoch <= generation/);
  assert.match(picker, /! available \|\| epoch == 0 \|\| epoch != generation \|\| ! explicitRowClick/);
  assert.match(picker, /available = false;\s+if \(! stillRegularApplication/);
  assert.match(picker, /displayed.pid == helperPid \|\| displayed.pid == hostPid/);
  assert.match(picker, /! sameRegularProcess\(displayed, sameUserNow\)/);
  assert.match(picker, /shown.parentPid > 0[\s\S]*shown.birthMicroseconds == current.birthMicroseconds/);
  assert.doesNotMatch(picker, /AudioDeviceStart|\.start\(|CoreAudio|parseQaLaunch/);
});

test('AppKit product row is re-read in place, with no permission or audio operations', () => {
  const appkit = readFileSync(new URL('../juce_shell/tools/app_compare_mac/ProductPickerAppKit.h', import.meta.url), 'utf8');
  assert.match(appkit, /! \[NSThread isMainThread\]/);
  assert.match(appkit, /application.activationPolicy != NSApplicationActivationPolicyRegular/);
  assert.match(appkit, /identifyProcess\(pid\)/);
  assert.match(appkit, /current.pid != pid \|\| application.terminated \|\| application.processIdentifier != pid/);
  assert.match(appkit, /readRegularPickerApplication\(representedRow, helperPid, hostPid\)/);
  assert.doesNotMatch(appkit, /runningApplicationsWithBundleIdentifier|AudioDeviceStart|SCStream|TCC/);
});

test('processor exposes only an authenticated non-RT product port, not a QA endpoint', () => {
  const read = name => readFileSync(new URL('../juce_shell/' + name, import.meta.url), 'utf8');
  const body = read('src/PluginProcessorPostApp.cpp');
  assert.equal((body.match(/postAppPort->authenticatedProduct\(\)/g) || []).length, 2);
  assert.equal((body.match(/role == Role::Post && onPostAppControlThread\(\) && postAppPort/g) || []).length, 2);
  assert.equal((body.match(/appRefOutput\.observedOutputEpoch\s*\(\s*\)/g) || []).length, 1);
  assert.match(body, /const auto facts = currentPostAppHostFacts\(\);\s*const auto heard = appRefOutput\.observedOutputEpoch\(\);\s*auto view = hypha::app_compare::presentAuthenticatedPostAppSnapshot\(\s*snapshot, facts\.hostLive, heard, facts\.aEpoch\);/);
  assert.match(body, /view\.hearingApp = view\.phase == hypha::app_compare::PostAppSnapshot::Phase::listening\s*&& view\.twoMix && facts\.hostLive && heard != 0 && heard == view\.generation;[\s\S]*?return view;/);
  assert.match(body, /postAppOutputWitness.read \(host, heartbeatLive\(\), requested, after\)/);
  assert.match(body, /return Result::unavailable/);
  assert.doesNotMatch(body, /appRefTrialEndpoint|launchPostHelperMac|select\(/);
  assert.match(read('src/ProcessorPostAppMembers.h'), /std::unique_ptr<hypha::app_compare::PostHelperProcessorPort> postAppPort;/);
  assert.match(read('src/ReferenceTargetProcessorApi.h'), /requestPostAppAction[\s\S]*postAppSnapshot/);
  assert.match(read('CMakeLists.txt'), /src\/PluginProcessorPostApp.cpp/);
  const policy = read('src/app_compare/PostHelperProcessorPort.h');
  assert.match(policy, /! heartbeat \|\| observedEpoch != result.generation/);
  assert.match(policy, /actualAOutputEpoch != 0 && actualAOutputEpoch == result.generation/);
});

test('only a fresh verified hello latches one private control lifetime, and close revokes it', () => {
  const read = file => readFileSync(new URL('../juce_shell/src/app_compare/' + file, import.meta.url), 'utf8');
  const shape = read('PostHelperMacLaunch.h');
  const native = read('PostHelperMacLaunch.cpp');
  assert.match(shape, /currentEpoch == admittedEpoch[\s\S]*fd == admittedFd[\s\S]*pid == admittedPid/);
  assert.match(shape, /PostHelperMacLaunch\(const PostHelperMacLaunch&\) = delete/);
  assert.match(shape, /private:\s+std::uint64_t admittedEpoch = 0/);
  assert.match(native, /launched.admittedEpoch != 0 \|\| launched.bundle != PostHelperBundleAdmission::verified/);
  assert.match(native, /if \(! admitPostHelperHello\(offer, reply, verifyRunningPostHelper\(child\)\)\)\s+return false;\s+launched.admittedPid = launched.pid;\s+launched.admittedFd = launched.fd;\s+launched.admittedEpoch = epoch;/);
  const retire = native.slice(native.indexOf('void closePostHelperMacChannel'));
  assert.ok(retire.indexOf('launched.admittedEpoch = 0') < retire.indexOf('::close(fd)'));
});

test('helper routes the product mode separately and never attests a missing receiver', () => {
  const read = file => readFileSync(new URL('../juce_shell/tools/app_compare_mac/' + file, import.meta.url), 'utf8');
  const main = read('HelperMain.mm').split('int main(').at(-1);
  const entry = read('HelperProductEntry.h');
  assert.ok(main.indexOf('matchProductBootstrapArguments(') < main.indexOf('parseQaLaunch('));
  assert.match(main, /return mac::runProductHelperEntry\(argc, argv, nullptr\)/);
  assert.match(entry, /! receiver \|\| ! receiver->canAcceptPrivateControl\(\)\)\s+return unavailable/);
  assert.match(entry, /if \(! replyToProductBootstrap\(argc, argv, accepted\)\)\s+return unavailable;\s+return receiver->runAuthenticatedControl\(3, accepted\)/);
  assert.doesNotMatch(entry, /parseQaLaunch|AudioDeviceStart\(|NSWorkspace|--source-pid/);
});

test('the isolated native control slice only reads close on the current authenticated lifetime', () => {
  const read = file => readFileSync(new URL('../juce_shell/' + file, import.meta.url), 'utf8');
  const wire = read('src/app_compare/PostHelperPrivateClose.h');
  const child = read('tools/app_compare_mac/HelperProductCloseReceiver.h');
  const parent = read('src/app_compare/PostHelperMacLaunch.cpp');
  assert.match(wire, /bytes\[2\] !=|bytes\[2\] == 'C' && bytes\[3\] == 'L'/);
  assert.match(wire, /load64\(bytes \+ 8\) == authenticated.epoch/);
  assert.match(wire, /load64\(bytes \+ 16\) == authenticated.challengeLow/);
  assert.match(wire, /load64\(bytes \+ 24\) == authenticated.challengeHigh/);
  const boundedRead = child.slice(0, child.indexOf('class ProductControlClosePump'));
  assert.equal((boundedRead.match(/HelperLive::validEndpoint\(fd, parent\)/g) || []).length, 2);
  assert.match(child, /parent > 1 && ::getppid\(\) == parent && HelperLive::validEndpoint\(fd, parent\)/);
  assert.match(child, /steady_clock::now\(\) \+ postHelperHelloTimeout/);
  assert.match(parent, /if \(! launched.controlAuthenticated\(currentEpoch\)\)\s+return false;[\s\S]*writePostHelperPrivateClose/);
  assert.doesNotMatch(child, /AudioDevice|NSApplication|start\(/);
});

test('verified product audio forwards only current-format packets without selecting playback', () => {
  const read = name => readFileSync(new URL('../juce_shell/' + name, import.meta.url), 'utf8');
  const ingress = read('src/app_compare/PostHelperAudioIngress.h');
  const mac = read('src/app_compare/PostHelperMacLaunch.cpp');
  assert.match(mac, /if \(! launched.controlAuthenticated\(currentEpoch\)\)\s+return PostHelperAudioResult::inactive;\s+return forwardAdmittedPostHelperAudio/);
  assert.match(ingress, /! output.armedForIngress\(verified.epoch\)/);
  assert.match(ingress, /admitted.id.sessionLow != verified.challengeLow\s*\|\| admitted.id.sessionHigh != verified.challengeHigh/);
  assert.match(ingress, /decoded.identity.generation != admitted.id.generation\s*\|\| decoded.identity.formatGeneration != admitted.id.formatGeneration/);
  assert.match(ingress, /! decoded.captureTimeValid \|\| decoded.hasGap/);
  assert.match(ingress, /permission != PostHelperRefCommands::CaptureAdmission::userPermitted\)\s*\{\s*output.stop\(\)/);
  assert.match(ingress, /output.productFrameAccepted\(verified.epoch\)\s*\? output.input\(packet, size, nowNs\)\s*: output.inputFirstApprovedProductFrame\(verified.epoch, packet, size, nowNs\)/);
  assert.doesNotMatch(ingress, /output.select|output.render|audioValid/);
  assert.match(read('tests/AppCompareRefOutputTest.cpp'), /if \(! productIngress\(\)\) return 7/);
});

test('product audio pump gates every nonblocking read and keeps bounded incremental frames', () => {
  const read = name => readFileSync(new URL('../juce_shell/' + name, import.meta.url), 'utf8');
  const pump = read('src/app_compare/PostHelperMacAudioPump.h');
  const framing = read('src/app_compare/PostHelperAudioFraming.h');
  assert.ok(pump.indexOf('! channel.controlAuthenticated(currentEpoch)') < pump.indexOf('::recv('));
  assert.ok(pump.indexOf('! route.armedForIngress(currentEpoch)') < pump.indexOf('::recv('));
  assert.match(pump, /turn < 12/);
  assert.match(pump, /::recv\(channel.fd, framing.writeAt\(\), framing.remaining\(\), MSG_DONTWAIT\)/);
  assert.match(pump, /framing.pending\(\) && now >= frameDeadline/);
  assert.match(pump, /forwardVerifiedPostHelperMacAudio\(channel, currentEpoch, route/);
  assert.match(pump, /if \(route.armedForIngress\(ownedEpoch\)\)\s+route.stop\(\)/);
  assert.match(framing, /target < minimumPayload \|\| target > maximumPayload/);
  assert.match(framing, /bytes\[i\] = 0/);
  assert.doesNotMatch(pump, /::connect\(|::socket\(|AudioDevice|output.select|ControlEvent/);
  assert.match(read('tests/AppCompareRefOutputTest.cpp'), /if \(! productFraming\(\)\) return 8/);
});

test('native worker lifetime starts from verified launch and waits for owned retirement', () => {
  const path = new URL('../juce_shell/src/app_compare/PostHelperMacWorkerSession.h', import.meta.url);
  const worker = readFileSync(path, 'utf8');
  assert.match(worker, /channel\(launchPostHelperMac\(epoch != 0 \? decision/);
  assert.match(worker, /verifyPostHelperMacHello\(channel, child, epoch\)\)\s+state_ = State::controlReady/);
  assert.match(worker, /else\s*\{\s*closePostHelperMacChannel\(channel\);\s*state_ = State::retiring/);
  assert.match(worker, /! channel.controlAuthenticated\(epoch\)[\s\S]*! route.armedForIngress\(epoch\)[\s\S]*audio.service\(channel, epoch/);
  assert.match(worker, /if \(route.armedForIngress\(epoch\)\)\s+route.stop\(\);\s*\(void\) requestVerifiedPostHelperClose\(channel, epoch\);\s*closePostHelperMacChannel\(channel\)/);
  assert.match(worker, /if \(! pollPostHelperMacRetired\(channel\)\)\s+return false;\s*state_ = State::quiescent/);
  assert.doesNotMatch(worker, /AudioDevice|::kill\(|std::thread|appRefTrialEndpoint/);
});

test('product child encodes admitted audio with the same private identity and a bounded writer', () => {
  const source = readFileSync(new URL('../juce_shell/tools/app_compare_mac/HelperProductAudioSender.h', import.meta.url), 'utf8');
  assert.match(source, /adapter.identity = \{control.challengeLow, control.challengeHigh, audioGeneration, formatGeneration\}/);
  assert.match(source, /currentEpoch != epoch \|\| ! capturePermittedNow/);
  assert.match(source, /wire::store32\(buffer.data\(\), static_cast<std::uint32_t>\(bytes\)\)/);
  assert.match(source, /! capturePermittedNow \|\| parent <= 1 \|\| ::getppid\(\) != parent\s*\|\| ! HelperLive::validEndpoint/);
  assert.match(source, /owner != &encoder \|\| endpoint != fd \|\| encoder.size\(\) != frameSize/);
  assert.match(source, /attempt < 4/);
  assert.match(source, /frameSize - offset, MSG_DONTWAIT/);
  assert.doesNotMatch(source, /AudioDeviceStart|::connect\(|writeFile|parseQaLaunch/);
});

test('format receipt agrees with independent scope but never arms the output', () => {
  const file = new URL('../juce_shell/src/app_compare/PostHelperAudioFormatAgreement.h', import.meta.url);
  const agreement = readFileSync(file, 'utf8');
  assert.match(agreement, /verified.epoch != offered.controlEpoch \|\| verified.epoch != expected.controlEpoch/);
  assert.match(agreement, /id.formatGeneration != expected.identity.formatGeneration/);
  assert.match(agreement, /offered.rateHz != expected.rateHz \|\| offered.clockDomain != expected.clockDomain/);
  assert.match(agreement, /return \{id, offered.rateHz, offered.clockDomain, offered.layout, localMaximumAgeNs\}/);
  assert.doesNotMatch(agreement, /armQuiescent\(|audioValid|select\(|CoreAudio/);
});

test('product worker control mailbox uses verified source and lets an explicit stop supersede queued work', () => {
  const read = file => readFileSync(new URL('../juce_shell/src/app_compare/' + file, import.meta.url), 'utf8');
  const box = read('PostHelperControlMailbox.h');
  const mac = read('PostHelperMacLaunch.cpp');
  assert.match(mac, /owner != 0 && inspectPostHelperMacBundle\(version\) == PostHelperBundleAdmission::verified\s*&& mailbox.activateVerifiedOwner\(owner\)/);
  assert.match(box, /private:\s*#if defined\(__APPLE__\)\s*friend bool verifyPostHelperLaunchAvailability/);
  assert.match(box, /std::unique_lock<std::mutex> lock\(gate, std::try_to_lock\)/);
  // request() only: a stop or return to A waits for the gate; other actions never block (Astra 12-13 A-2).
  const req = box.slice(box.indexOf('PostAppRequestResult request('), box.indexOf('PostAppSnapshot snapshot('));
  assert.match(req, /action == PostAppAction::stop \|\| action == PostAppAction::returnToA;/);
  assert.match(req, /lock\(gate, std::defer_lock\)/);
  assert.match(req, /if \(stopping\)\s*lock\.lock\(\);\s*else if \(! lock\.try_lock\(\)\)/);
  assert.match(req, /if \(queued && ! stopping\)/);
  assert.match(box, /verifiedOwner <= lastOwner/);
  assert.match(box, /owner.store\(0, std::memory_order_release\);\s*queued.reset\(\);\s*presentation = \{\}/);
  assert.doesNotMatch(box, /::recv\(|::send\(|AudioDeviceStart|std::thread/);
});

test('mailbox dispatch checks active child ownership and revokes a failed effect', () => {
  const file = new URL('../juce_shell/src/app_compare/PostHelperWorkerDispatch.h', import.meta.url);
  const flow = readFileSync(file, 'utf8');
  assert.match(flow, /const auto queued = mailbox.take\(owner\)/);
  assert.match(flow, /! sink.controlSessionAuthenticated\(prior.generation\)[\s\S]*PostHelperLifecycle::Event::ownerLost/);
  assert.match(flow, /const bool teardown = queued->action == PostAppAction::stop\s*\|\| queued->action == PostAppAction::returnToA/);
  assert.match(flow, /! dispatchPostHelperEffect\(sink, now.generation, step.effect\)[\s\S]*sink.disarmE\(now.generation\);\s*mailbox.revoke\(owner\)/);
  assert.match(flow, /commands.snapshot\(true, false, 0\)/);
  assert.doesNotMatch(flow, /::send\(|::recv\(|AudioDevice|presentAuthenticatedPostAppSnapshot/);
});

test('audio worker lease rejects late frames before forwarding and only then extends', () => {
  const read = n => readFileSync(new URL('../juce_shell/' + n, import.meta.url), 'utf8');
  const lease = read('src/app_compare/PostHelperAudioLease.h');
  const pump = read('src/app_compare/PostHelperMacAudioPump.h');
  assert.match(lease, /generation <= lastGeneration \|\| active/);
  assert.match(lease, /generation == lastGeneration && now < expires/);
  assert.match(lease, /if \(! isLive\(generation, now\)\)\s*return false;\s*expires = now \+ noAudioLimit/);
  assert.ok(pump.indexOf('! liveness.isLive(currentEpoch, complete)') < pump.indexOf('forwardVerifiedPostHelperMacAudio'));
  assert.match(pump, /ingress != PostHelperAudioResult::forwarded\s*\|\| ! liveness.forwarded\(currentEpoch, complete\)/);
  assert.match(read('tests/AppCompareRefOutputTest.cpp'), /static_assert\(productLease\(\)\)/);
});

test('return to A witness insists on a new current POST callback and a live host', () => {
  const read = n => readFileSync(new URL('../juce_shell/' + n, import.meta.url), 'utf8');
  const witness = read('src/app_compare/PostHelperAReturnWitness.h');
  assert.match(witness, /stamp.epoch != generation \|\| stamp.callback <= latest/);
  assert.match(witness, /confirmed = stamp.output == Output::ordinaryUnityPostA/);
  assert.match(witness, /liveHostCallback && confirmed && epoch == generation && currentCallback == latest/);
  assert.match(read('tests/AppCompareRefOutputTest.cpp'), /static_assert\(productReturnWitness\(\)\)/);
  const snapshot = read('src/app_compare/PostHelperProcessorPort.h');
  assert.match(snapshot, /result.aOutputConfirmed = result.phase == Phase::recovering && heartbeat\s*&& actualAOutputEpoch != 0 && actualAOutputEpoch == result.generation/);
});


test('product picker cancellation cannot authorize start or cross a generation', () => {
  const read = n => readFileSync(new URL('../juce_shell/' + n, import.meta.url), 'utf8');
  const owner = read('tools/app_compare_mac/HelperProductChooserOwner.h');
  const launcher = read('src/app_compare/PostHelperMacLaunch.cpp');
  const session = read('src/app_compare/PostHelperMacWorkerSession.h');
  assert.match(owner, /generation == offer.epoch[\s\S]*HelperLive::validEndpoint/);
  assert.match(owner, /if \(! chosen.hasSelection\(\)\)\s*\{\s*s.selection.reportCancellation\(\)/);
  assert.match(launcher, /launched.confirmedChoice = confirmed;\s*return confirmed \? Result::confirmed : Result::cancelled/);
  assert.match(launcher, /! launched.confirmedChoice \|\| launched.authorizedStart/);
  assert.match(session, /if \(step == Result::cancelled\)[\s\S]*owner.observeChoiceCancelled\(epoch\);[\s\S]*retire\(route\)/);
});

test('product control has one reader per phase and retires an attempted capture', () => {
  const source = readFileSync(new URL('../juce_shell/tools/app_compare_mac/HelperProductControlLifetime.h', import.meta.url), 'utf8');
  assert.match(source, /state != Phase::notShown[\s\S]*! endpointCurrent\(\)[\s\S]*! native.readyToTry\(offer.epoch\)/);
  const capture = source.indexOf('native.begin(');
  const start = source.indexOf('chooser.takeStartGrant()');
  const close = source.indexOf('closePump.pollOnce()');
  assert.ok(start > 0 && capture > start && close > capture);
  assert.match(source.slice(start, capture), /! grant.hasSelection\(\)[\s\S]*! endpointCurrent\(\)[\s\S]*startAttempted = true/);
  assert.match(source.slice(close), /Close::lost \|\| control == Close::closeRequested[\s\S]*! native.service\(offer.epoch\)[\s\S]*return stop\(\)/);
  assert.match(source, /if \(startAttempted\)\s*\{\s*startAttempted = false;\s*native.retire\(offer.epoch\)/);
  assert.doesNotMatch(source, /AudioDeviceStart|authorizeAudio|allowE/);
});

test('native APP tap requires independent admission and copies only bounded callback audio', () => {
  const p = new URL('../juce_shell/tools/app_compare_mac/HelperProductTapAudioOwner.h', import.meta.url);
  const owner = readFileSync(p, 'utf8');
  assert.match(owner, /admission.currentPermission\(offer.epoch\)[\s\S]*approved.epoch != offer.epoch[\s\S]*tap.startProduct/);
  assert.match(owner, /const bool authorized = currentPermissionMatches\(\);[\s\S]*tap\.service\(authorized\)[\s\S]*const bool authorizedAtSend = currentPermissionMatches\(\);[\s\S]*writer\.send\(fd, parent, \*encoder, authorizedAtSend\)/);
  const audio = owner.slice(owner.indexOf('static bool capture'), owner.indexOf('static void invalidate'));
  assert.match(audio, /block.frames > wire::maxFrames \|\|[\s\S]*>= slots/);
  assert.match(audio, /std::memcpy[\s\S]*produced.store\(w \+ 1, std::memory_order_release\)/);
  assert.doesNotMatch(audio, /::send|::recv|malloc|lock_guard|std::mutex/);
  assert.match(owner, /retired = true;\s*callbackEpoch.store\(0, std::memory_order_release\);\s*tap.stop\(\);[^\n]*\n\s*for \(auto& item : queue\)\s*clear\(item\)/);
});

test('POST will not report ordinary A from a callback preceding the return request', () => {
  const read = name => readFileSync(new URL('../juce_shell/src/' + name, import.meta.url), 'utf8');
  const control = read('PluginProcessorPostApp.cpp');
  const callback = read('PluginProcessorAudition.cpp');
  assert.match(control, /postAppReturnAfterCallback.store\(hostProcessHeartbeatValue\(\)[\s\S]*postAppReturnRequested.store\(returning \? before.generation/);
  const witness = read('app_compare/PostAppOutputWitness.h');
  assert.match(witness, /if \(before % 2 != 0 \|\| ! live \|\| requested == 0 \|\| host <= requestedAfter\)\s*return result;/);
  assert.match(witness, /before == revision.load\(\) && epoch == requested && callback == host/);
  assert.match(control, /postAppOutputWitness.read \(host, heartbeatLive\(\), requested, after\);\s*if \(hostProcessHeartbeatValue\(\) != host\)\s*return \{host, 0, 0, result.hostLive\};/);
  assert.match(callback, /postAppReturnRequested.load \(std::memory_order_acquire\) == appReturning[\s\S]*callback > postAppReturnAfterCallback.load/);
  assert.match(callback, /ordinaryPostUnchanged && ! referenceAttenuated && ! appRefOutput.armed\(\)/);
});

test('native coordinator publishes one chooser and waits for both retirement proofs', () => {
  const url = new URL('../juce_shell/src/app_compare/PostHelperMacWorkerSession.h', import.meta.url);
  const b = readFileSync(url, 'utf8');
  assert.match(b, /! controlSessionAuthenticated\(epoch\) \|\| chooserPublished[\s\S]*Control::Event::helloVerified[\s\S]*step.effect.actions != Control::choose/);
  assert.match(b, /! controlSessionAuthenticated\(epoch\) \|\| ! chooserPublished[\s\S]*pollVerifiedPostHelperChoice/);
  assert.match(b, /return pollRetired\(\) && callbackFenced/);
  assert.match(b, /quiescencePublished \|\| ! pollOwnedQuiescence\(callbackFenced\)[\s\S]*Control::Event::quiescent[\s\S]*step.effect.phase != Control::Phase::idle/);
});

test('serialized POST product owner progresses a Change only after the owned callback fence', () => {
  const file = new URL('../juce_shell/src/app_compare/PostHelperMacProductOwner.h', import.meta.url);
  const b = readFileSync(file, 'utf8');
  assert.match(b, /child->pollOwnedQuiescence\(facts.callbackFenced\)[\s\S]*child->publishOwnedQuiescence[\s\S]*child.reset\(\)[\s\S]*finished->verifyForChange[\s\S]*commands.request\(PostAppAction::choose, candidate/);
  assert.match(b, /controlSessionAuthenticated\(epoch\)[\s\S]*sendOwnerStart\(commands, route\)/);
  assert.match(b, /if \(route.armedForIngress\(epoch\)\)\s*route.stop\(\)/);
  assert.doesNotMatch(b, /::recv\(|::send\(|AudioDeviceStart/);
});

test('POST socket owner disarms its own epoch when the verified mailbox owner changes', () => {
  const folder = '../juce_shell/src/app_compare/';
  const a = readFileSync(new URL(folder + 'PostHelperControlMailbox.h', import.meta.url), 'utf8');
  const b = readFileSync(new URL(folder + 'PostHelperMacProductOwner.h', import.meta.url), 'utf8');
  assert.match(a, /expectedOwner != 0 && owner.load\(std::memory_order_acquire\) == expectedOwner/);
  assert.match(b, /shuttingDown \|\| ! mailbox.ownsVerifiedGeneration\(mailboxOwner\)[\s\S]*shutdownOneTurn/);
  assert.match(b, /disarmE\(lastEpoch\);\s*mailbox.revoke\(mailboxOwner\);[\s\S]*pollOwnedQuiescence\(callbackFenced\)[\s\S]*child.reset\(\)/);
  assert.match(b, /! shuttingDown && mailbox.ownsVerifiedGeneration\(mailboxOwner\)\s*&& child && child->controlSessionAuthenticated/);
});

test('same-turn effect revocation cannot be followed by APP transport activity', () => {
  const url = new URL('../juce_shell/src/app_compare/PostHelperMacProductOwner.h', import.meta.url);
  const code = readFileSync(url, 'utf8');
  assert.match(code, /servicePostHelperControlRequest\(mailbox,[\s\S]*if \(! mailbox.ownsVerifiedGeneration\(mailboxOwner\)\)\s*\{\s*\(void\) shutdownOneTurn\(facts.callbackFenced\);\s*return;[\s\S]*serviceActive\(\)/);
  assert.match(code, /serviceActive\(\);\s*if \(! child \|\| shuttingDown\)\s*return;/);
  assert.match(code, /void serviceActive\(\) noexcept[\s\S]*! controlSessionAuthenticated\(lastEpoch\)[\s\S]*pollConfirmedChoice/);
});

test('APP preserves verified refusal reasons and does not infer them from an unknown native end', () => {
  const read = file => readFileSync(new URL('../juce_shell/src/app_compare/' + file, import.meta.url), 'utf8');
  const owner = read('PostHelperMacProductOwner.h');
  const from = owner.indexOf('if (availability == Native::unavailable');
  const until = owner.indexOf('nativePermission = Admission::userPermitted;', from);
  assert.ok(from >= 0 && until > from);
  const unknown = owner.slice(from, until);
  assert.match(unknown, /const auto rejected = child->observeNativeUnavailable\(commands\);[\s\S]*?dispatchPostHelperEffect\(\*this, lastEpoch, rejected.effect\)\)\s*child->retire\(route\);\s*return;/);
  assert.doesNotMatch(unknown, /select\(true\)|enableApprovedAudition\(|armApprovedIngress\(/);
  const session = read('PostHelperMacWorkerSession.h');
  assert.match(session, /observeNativeUnavailable\(PostHelperRefCommands& owner\) noexcept[\s\S]*?owner.observeCaptureEnded\(epoch,[\s\S]*?Ending::stoppedOrUnknown\);/);
  assert.match(session, /if \(permission == Admission::permissionDenied \|\| permission == Admission::protectedAudio\)\s*\{\s*retire\(route\);\s*return Result::retired;/);
  const commands = read('PostHelperRefCommands.h');
  assert.match(commands, /if \(permission == CaptureAdmission::permissionDenied\)\s*return observe\(epoch, Event::permissionDenied\);\s*if \(permission == CaptureAdmission::protectedAudio\)\s*return observe\(epoch, Event::protectedSource\);/);
  assert.match(commands, /observeCaptureEnded\(std::uint64_t epoch, SourceEvidence proof,\s*CaptureEnding ending\) noexcept\s*\{\s*if \(! isCurrent\(epoch\) \|\| ! sameSelectedSource\(proof\)/);
  assert.match(commands, /case CaptureEnding::permissionDenied: return apply\(epoch, Event::permissionDenied\);\s*case CaptureEnding::protectedAudio: return apply\(epoch, Event::protectedSource\);/);
  assert.match(commands, /case CaptureEnding::stoppedOrUnknown: return apply\(epoch, Event::captureUnavailable\);/);
  const lifecycle = read('PostHelperLifecycle.h');
  assert.match(lifecycle, /case Event::permissionDenied:\s*return finish\(Reason::permission\);/);
  assert.match(lifecycle, /case Event::protectedSource:\s*return finish\(Reason::protectedAudio\);/);
  assert.match(lifecycle, /case Event::captureUnavailable:\s*return finish\(Reason::captureUnavailable\);/);
  assert.match(lifecycle, /constexpr Outcome finish\(Reason reason\) noexcept[\s\S]*?return \{phase, restoreA \| retire, reason\};/);
});

test('product helper mounts only from a separately linked live native admission source', () => {
  const read = n => readFileSync(new URL('../juce_shell/tools/app_compare_mac/' + n, import.meta.url), 'utf8');
  assert.match(read('HelperTarget.cmake'), /if\(TARGET hypha_app_native_admission\)[\s\S]*target_link_libraries\(hypha_app_helper PRIVATE hypha_app_native_admission\)[\s\S]*HYPHA_APP_NATIVE_ADMISSION_TARGET=1/);
  const main = read('HelperMain.mm');
  assert.match(main, /makeVerifiedProductNativeAdmission\(\)[\s\S]*nativeAdmission && nativeAdmission->available\(\)[\s\S]*HelperProductTapAudioOwner audio\(\*nativeAdmission\)[\s\S]*runProductHelperEntry\(argc, argv, &receiver\)[\s\S]*runProductHelperEntry\(argc, argv, nullptr\)/);
  assert.match(read('HelperProductTapAudioOwner.h'), /std::unique_ptr<ProductNativeAdmissionSource> makeVerifiedProductNativeAdmission\(\) noexcept;/);
});

test('only deferred macOS POST can mount the explicitly linked product port', () => {
  const read = n => readFileSync(new URL('../juce_shell/' + n, import.meta.url), 'utf8');
  const body = read('src/PluginProcessorService.cpp');
  assert.match(read('CMakeLists.txt'), /if\(TARGET hypha_mac_post_app_product_service AND TARGET hypha_app_native_admission\)[\s\S]*target_link_libraries\(\$\{TARGET\} PRIVATE hypha_mac_post_app_product_service\)[\s\S]*HYPHA_POST_APP_PRODUCT_SERVICE_TARGET=1/);
  const schedule = body.slice(body.indexOf('void KirinHyphaProcessorBase::requestServiceTimer()'),
                              body.indexOf('void KirinHyphaProcessorBase::timerCallback()'));
  assert.match(schedule, /isThisTheMessageThread\(\)\)\s*startTimer \(50\);\s*else\s*triggerAsyncUpdate\(\);/);
  assert.match(schedule, /void KirinHyphaProcessorBase::handleAsyncUpdate\(\)\s*\{\s*startTimer \(50\);/);
  assert.doesNotMatch(schedule, /makeVerifiedMacPostAppProductPort/);
  const timerBegin = body.slice(body.indexOf('void KirinHyphaProcessorBase::timerCallback()'),
                                body.indexOf('// B-126 + Logic stopped-state fix:'));
  assert.match(timerBegin, /HYPHA_POST_APP_PRODUCT_SERVICE_TARGET[\s\S]*role == Role::Post && ! postAppMountAttempted\)\s*\{\s*postAppMountAttempted = true;\s*postAppPort = hypha::app_compare::makeVerifiedMacPostAppProductPort \(appRefOutput\)/);
  assert.doesNotMatch(read('src/PluginProcessor.cpp'), /makeVerifiedMacPostAppProductPort/);
  assert.match(read('src/PluginProcessorLifecycle.cpp'), /stopTimer\(\);[\s\S]*postAppPort.reset\(\)/);
});

test('APP trial links its POST service and helper to the live native format', () => {
  const read = n => readFileSync(new URL('../juce_shell/' + n, import.meta.url), 'utf8');
  assert.match(read('CMakeLists.txt'), /if\(APPLE OR WIN32\)\s*set\(_app_default ON\)\s*else\(\)\s*set\(_app_default OFF\)\s*endif\(\)\s*option\(KIRIN_HYPHA_APP_REF_TRIAL\s+"[^"]+" \$\{_app_default\}\)\s*include\(cmake\/AppProductTargets.cmake\)/);
  const targets = read('cmake/AppProductTargets.cmake');
  assert.match(targets, /if\(APPLE AND KIRIN_HYPHA_APP_REF_TRIAL\)[\s\S]*add_library\(hypha_mac_post_app_product_service STATIC[\s\S]*add_library\(hypha_app_native_admission STATIC/);
  const service = read('src/app_compare/PostHelperMacService.cpp');
  assert.match(service, /verifyPostHelperLaunchAvailability\(mailbox, 1, HYPHA_POST_APP_PRODUCT_VERSION\)[\s\S]*owner\.serviceOneTurn\(evidence\)/);
  assert.doesNotMatch(service, /select\(true\)/);
  assert.match(read('src/app_compare/PostHelperMacProductOwner.h'), /const auto hello = child->admittedOffer\(\);\s*auto& expected = facts.expected;[\s\S]*?expected.identity.sessionLow = hello.challengeLow;\s*expected.identity.sessionHigh = hello.challengeHigh;[\s\S]*?agreePostHelperAudioFormat\(hello, native, expected, facts.maximumFrameAgeNs\)/);
  const native = read('tools/app_compare_mac/HelperProductNativeAdmission.mm');
  assert.match(native, /@available\(macOS 14\.2, \*\)[\s\S]*NSAudioCaptureUsageDescription[\s\S]*currentNativeFormat\(\)/);
  assert.match(read('src/app_compare/PostHelperProductFacts.h'), /kAudioHardwarePropertyDefaultOutputDevice[\s\S]*kAudioDevicePropertyNominalSampleRate/);
});

test('a locally owned block retires audible APP evidence when APP render is skipped', () => {
  const r = n => readFileSync(new URL('../juce_shell/' + n, import.meta.url), 'utf8');
  const callback = r('src/PluginProcessorAudition.cpp');
  const block = callback.slice(callback.indexOf('if (localBlindProductSession.render'),
                               callback.indexOf('// 仕様 A'));
  assert.match(block, /noteHostBlockWithoutPostAppOutput\(\)[\s\S]*return;/);
  assert.match(callback, /void KirinHyphaProcessorBase::noteHostBlockWithoutPostAppOutput\(\) noexcept[\s\S]*role != Role::Post[\s\S]*appRefOutput.noteHostBlockWithoutApp\(\)[\s\S]*postAppOutputWitness.publish \(0, 0\)/);
  assert.match(r('src/app_compare/AppCompareRefOutput.h'), /noteHostBlockWithoutApp\(\) noexcept\s*\{\s*dawPresent\.store \(false, std::memory_order_release\);\s*noteOutput \(0\);\s*\}/);
  assert.match(r('tests/AppCompareRefOutputTest.cpp'), /noteHostBlockWithoutApp\(\)[\s\S]*observedOutputEpoch\(\) != 0 \|\| ! route.armed\(\)/);
});

test('POST callbacks that skip comparisons cannot prolong output evidence', () => {
  const r = n => readFileSync(new URL('../juce_shell/src/' + n, import.meta.url), 'utf8');
  const normal = r('ProcessorAudioCallback.h');
  const double = r('PluginProcessorPrecision.cpp');
  for (const code of [normal, double]) {
    const skip = code.slice(code.indexOf('if (hyphaHandle == nullptr || actual <'));
    assert.match(skip, /^if \(hyphaHandle == nullptr \|\| actual < juce::jmax \([^)]+\)\)\s*\{[^}]*noteHostBlockWithoutPostAppOutput\(\);[^}]*return;/);
  }
  assert.match(normal, /pushPairedAnalysis \(0,[^\n]*\);[^}]*noteHostBlockWithoutPostAppOutput\(\);[^}]*return;/);
  assert.match(double, /feedNoMeasurement \(static_cast<uint32_t> \(channels\)\);\s*\}[^}]*noteHostBlockWithoutPostAppOutput\(\);[^}]*return;/);
});

test('active native APP transport retires before reading on changed independent format evidence', () => {
  const r = n => readFileSync(new URL('../juce_shell/src/app_compare/' + n, import.meta.url), 'utf8');
  const session = r('PostHelperMacWorkerSession.h');
  assert.match(session, /if \(! stillMatchesPostHelperAudioFormat\(\*approvedIngress, epoch, expected, maximumAgeNs\)\s*\|\| ! verifyPostHelperMacSource\(channel, epoch, selectedSource\)\)\s*\{\s*retire\(route\);\s*return Result::retired;\s*\}\s*const auto result = audio.service\(/);
  assert.match(r('PostHelperMacProductOwner.h'), /nativePermission = Admission::userPermitted;[\s\S]*?readAudio\(route, nativePermission, facts.expected, facts.maximumFrameAgeNs\)/);
});

test('verified native APP entry is visible before the first chooser without an audio claim', () => {
  const r = n => readFileSync(new URL('../juce_shell/src/app_compare/' + n, import.meta.url), 'utf8');
  const mailbox = r('PostHelperControlMailbox.h');
  assert.match(mailbox, /activateVerifiedOwner\(std::uint64_t verifiedOwner\)[\s\S]*presentation = \{PostAppSnapshot::Phase::idle, PostHelperLifecycle::Reason::none, 0, false\};[\s\S]*owner.store\(verifiedOwner/);
  assert.match(mailbox, /if \(! current\)\s*return \{\};/);
  assert.match(r('PostHelperMacProductOwner.h'), /if \(! child\)\s*\{\s*publish\(\);[^\n]*\n\s*return;/);
});

test('verified APP audio cannot resume an old audition after loss of host liveness', () => {
  const p = '../juce_shell/src/app_compare/';
  const read = file => readFileSync(new URL(p + file, import.meta.url), 'utf8');
  const owner = read('PostHelperMacProductOwner.h');
  assert.match(owner, /if \(! facts.hostLive && commands.armedCurrentSource\(lastEpoch\)\)\s*\{\s*const auto expired = commands.observe\(lastEpoch, C::Event::timedOut\);[\s\S]*?dispatchPostHelperEffect\(\*this, lastEpoch, expired.effect\)[\s\S]*?return;[\s\S]*?child->readAudio/);
  assert.match(read('PostHelperRefCommands.h'), /bool armedCurrentSource[\s\S]*?Phase::armed \|\| outcome.phase == Phase::listening/);
});

test('the product helper rechecks native permission before any queued audio write', () => {
  const owner = readFileSync(new URL('../juce_shell/tools/app_compare_mac/HelperProductTapAudioOwner.h', import.meta.url), 'utf8');
  assert.match(owner, /const bool authorized = currentPermissionMatches\(\);[\s\S]*?tap\.service\(authorized\)[\s\S]*?encoder->frame\(epoch, authorized,[\s\S]*?const bool authorizedAtSend = currentPermissionMatches\(\);\s*if \(! authorizedAtSend\)\s*return false;\s*return writer\.send/);
  assert.match(owner, /bool currentPermissionMatches\(\) const noexcept\s*\{\s*if \(! admission\.available\(\)\)[\s\S]*?current\.epoch == epoch[\s\S]*?current\.clockDomain == expected\.clockDomain/);
});

test('distributed macOS configure asks for APP in POST and does not compile it in PRE', () => {
  const read = file => readFileSync(new URL('../' + file, import.meta.url), 'utf8');
  for (const file of ['scripts/build_juce_universal.sh', 'scripts/build_aax_universal.sh', 'scripts/build_hypha.mjs']) {
    const source = read(file);
    assert.equal([...source.matchAll(/-DKIRIN_HYPHA_APP_REF_TRIAL=ON\b/g)].length, 1, file);
  }
  assert.doesNotMatch(read('scripts/build_aax_windows.ps1'), /APP_REF_TRIAL/);
  const product = read('juce_shell/CMakeLists.txt');
  const pre = product.match(/if\("\$\{TARGET\}" STREQUAL "KirinHyphaPRE"\)(\s*target_compile_definitions\(\$\{TARGET\} PRIVATE KIRIN_HYPHA_PRE_DISPLAY=1\)\s*)else\(\)/);
  assert.ok(pre, 'the explicit PRE block must be present');
  assert.doesNotMatch(pre[1], /APP_REF_TRIAL/);
  assert.equal([...product.matchAll(/if\(KIRIN_HYPHA_APP_REF_TRIAL\)/g)].length, 1);
});

test('explicit chooser asks the host main thread to yield to the helper bundle without waiting', () => {
  const launch = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperMacLaunch.cpp', import.meta.url), 'utf8');
  const activation = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperMacActivation.mm', import.meta.url), 'utf8');
  const session = readFileSync(new URL('../juce_shell/src/app_compare/PostHelperMacWorkerSession.h', import.meta.url), 'utf8');
  assert.match(session, /launchPostHelperMac[\s\S]*verifyPostHelperMacHello\(channel, child, epoch\)/);
  assert.match(launch, /yieldPostHelperActivation\(\);\s+if \(! writePostHelperHello\(frame\.data\(\), frame\.size\(\), offer\)[\s\S]*exchangePostHelperHelloBytes\(launched\.fd, frame, false/);
  assert.match(activation, /#if defined \(__MAC_14_0\) && __MAC_OS_X_VERSION_MAX_ALLOWED >= __MAC_14_0[\s\S]*NSApp\.isActive[\s\S]*yieldActivationToApplicationWithBundleIdentifier:@"com\.kirinmastering\.hypha\.apphelper"/);
  assert.match(activation, /void yieldPostHelperActivation\(\) noexcept[\s\S]*@available\(macOS 14\.0, \*\)[\s\S]*dispatch_async\(dispatch_get_main_queue\(\)[\s\S]*milliseconds\(1500\)[\s\S]*yieldToHelperBundle\(\)/);
  // The user's choice yields synchronously on the host main thread before the worker starts the helper.
  const postApp = readFileSync(new URL('../juce_shell/src/PluginProcessorPostApp.cpp', import.meta.url), 'utf8');
  assert.match(postApp, /onPostAppControlThread\(\)[\s\S]*Action::choose \|\| action == Action::start \|\| action == Action::change\)\s+hypha::app_compare::yieldPostHelperActivationNow\(\);\s+#endif\s+const auto result = postAppPort->request\(action\);/);
  const now = activation.slice(activation.indexOf('void yieldPostHelperActivationNow() noexcept'), activation.indexOf('void yieldPostHelperActivation() noexcept'));
  assert.match(now, /@available\(macOS 14\.0, \*\)\)\s+if \(\[NSThread isMainThread\]\) yieldToHelperBundle\(\);/);
  // Only where the helper sources are linked (the native test processor forces the APP macros without them).
  assert.match(postApp, /defined \(__APPLE__\) && defined \(KIRIN_HYPHA_APP_REF_TRIAL\) \\\s+&& defined \(HYPHA_POST_APP_PRODUCT_SERVICE_TARGET\)[\s\S]*#if defined \(HYPHA_POST_APP_YIELD_ON_CHOICE\)/);
  // The worker never blocks on the host main thread (teardown joins this worker).
  assert.doesNotMatch(activation, /dispatch_semaphore_wait|dispatch_sync|DISPATCH_TIME_FOREVER/);
});
