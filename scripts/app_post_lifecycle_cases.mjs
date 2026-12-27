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
  // The wrapper (ownership and the 5 ms crossfade back to A) and the App's own write live apart.
  const wrapper = readFileSync(new URL('../juce_shell/src/app_compare/AppCompareRefSwitch.h', import.meta.url), 'utf8');
  const outer = wrapper.slice(wrapper.indexOf('bool render ('), wrapper.indexOf('private:'));
  const entry = outer.slice(0, outer.indexOf('cutRequested.exchange'));
  assert.match(entry, /if \(! armed\(\) && ! switching\(\)\) return false;\s*const bool chosen = staysChosen \(hostRate, callback\);\s*const EndpointAccess access \(endpointBusy\);\s*if \(! access.owns\)/);
  // While another thread holds the endpoint: A only when the App was not being heard, otherwise silence for that block.
  assert.match(entry, /if \(! access.owns\)[^{]*\{\s*if \(! chosen [^;]*\) return false;[\s\S]*silence \(out, frames, channels\);[\s\S]*cutRequested\.store \(Cut::toSilence[^;]*;\s*playsSilence\.store \(true,[^;]*;\s*return true;/);
  assert.equal((entry.match(/return false;/g) || []).length, 3);
  assert.doesNotMatch(entry, /noteOutput|noOutput|audioReader/);
  assert.match(outer, /const bool app = armed\(\) && renderApp \(/);
  assert.match(outer, /! mayFade[\s\S]*beforeOutput\(\);\s*fade\.apply \(out, frames\);/);
  const block = render.slice(render.indexOf('bool renderApp ('));
  const owned = block.slice(block.indexOf('const auto revision'), block.indexOf('template<class Clock> static std::uint64_t readClock'));
  assert.equal((owned.match(/return noOutput\(\)/g) || []).length, 4);
  assert.doesNotMatch(owned, /return false;/);
  assert.match(render, /observedOutputEpoch\(\) const noexcept\s*\{\s*if \(! armed\(\)[\s\S]*?return 0;/);
  assert.match(render, /readerFenced\(\) const noexcept\s*\{ return ! armed\(\) && ! endpointBusy.load/);
  const writeAt = owned.indexOf('out[ch][i] =');
  const witnessAt = owned.indexOf('noteOutput (renderEpoch);');
  assert.ok(writeAt >= 0 && witnessAt > writeAt);
  assert.match(owned.slice(witnessAt), /^noteOutput \(renderEpoch\);\s*if \(! native\) heardEpoch\.store \(renderEpoch, std::memory_order_release\);[^\n]*\s*if \(observedRevision.load \(std::memory_order_relaxed\) != revision\)\s*observedRevision.store \(revision, std::memory_order_release\);\s*return true;/);
  assert.match(owned, /const auto renderEpoch = epoch.load \(std::memory_order_relaxed\)/);
  assert.match(owned.slice(0, writeAt), /selectionRevision.load \(std::memory_order_acquire\) != revision[\s\S]*?return noOutput\(\)/);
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
  assert.match(mac, /return admitPostHelperProtocol\(versionNumber\);/);
  // POST, the helper's plist and the installer check must name the same protocol.
  const read = file => readFileSync(new URL('../' + file, import.meta.url), 'utf8');
  const expected = read('juce_shell/src/app_compare/PostHelperProductBundle.h').match(/postHelperProductProtocol = (\d+);/)[1];
  assert.equal(read('juce_shell/tools/app_compare_mac/AudioCaptureInfo.plist')
    .match(/KirinHyphaProductControlProtocol<\/key><integer>(\d+)</)[1], expected);
  assert.equal(read('scripts/ls_release/pkg_app_helper.mjs').match(/KirinHyphaProductControlProtocol !== (\d+)/)[1], expected);
  assert.match(launch, /ownerDecision.actions != PostHelperLifecycle::launch/);
  assert.ok(launch.indexOf('inspectPostHelperMacBundle') < launch.indexOf('::posix_spawn('));
  assert.match(launch, /socketpair\(AF_UNIX, SOCK_STREAM/);
  assert.match(launch, /POSIX_SPAWN_CLOEXEC_DEFAULT/);
  // Only the screen's language, written by POST itself: nothing of the DAW's environment.
  assert.match(launch, /environment\[\] \{const_cast<char\*>\(postHelperLanguageEntry\([\s\S]{0,80}?\)\), nullptr\}/);
  assert.doesNotMatch(launch, /environ\b|getenv/);
  assert.match(launch, /spawnedNotAdmitted/);
  assert.doesNotMatch(launch, /--isolate-qa-source|posix_spawnp|activateIgnoringOtherApps/);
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
  assert.doesNotMatch(close, /waitpid\(-1/);
  // The one signal: a hung child of ours, still unreaped, three seconds after its channel closed.
  assert.equal((launch.match(/::kill\(/g) || []).length, 1);
  assert.match(close, /if \(result == 0 && launched\.closedAtMs != 0 && retireClockMs\(\) - launched\.closedAtMs >= 2000\)\s*\(void\) ::kill\(launched\.pid, SIGKILL\);/);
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

test('limited APP route preserves its file-free processing and independently observes restored DAW', () => {
  const check = (file, ...terms) => {
    const body = readFileSync(new URL('../' + file, import.meta.url), 'utf8');
    for (const term of terms) assert.ok(body.includes(term), file + ' missing ' + term);
  };
  const app = 'juce_shell/src/app_compare/';
  check(app + 'AppCompareMatch.h', 'monitorCeilingDbtp = -1.0', 'auto safe = monitorCeilingDbtp - e.peakDbtp',
        'std::max (0.0, referenceLufs - source.lufs - safeMaximumDb)');
  check(app + 'AppCompareLimiter.h', 'constexpr double ceiling = 0.8810');
  check(app + 'PostAppMatch.h', 'if (! present) return true', 'route.noteMatchTick(hasA, hasE',
        'if (! admissiblePlan(plan, epoch)) return;', 'if (! route.publishMatch(plan, press)) { goBeside(); return; }',
        'step = Step::beside;', 'return press == 0 && step == Step::measuring ? Result::pending : Result::matched;',
        'if (dawNow) reference = a.facts(dawTicks);', 'route.followMatch(planMatch(reference, heard, epoch), dawNow && quietDawTicks == 0)');
  check(app + 'AppCompareRefOutput.h', 'turn.pairOf(), attenuation < 0.f');
  check(app + 'PostAppMatchQueue.h', 'if (required) lost.store(true, std::memory_order_release);');
  check(app + 'AppMatchPresentation.h', 'showsAppReturnPending (state)', 'Last match: no DAW input', 'Last match: no APP input');
  check('juce_shell/src/HyphaReferenceAppEntry.h', 'more.onClick = [this] { menu(); }');
  check('docs/manual/reference.md', 'without stopping playback', 'Waiting for DAW output');
});

test('both APP guides cover the same six actions and distinguish the two loudness safeguards', () => {
  for (const [file, first] of [['reference.md', '1. Open **REFERENCE**'], ['reference.ja.md', '1. ミックスのPOST']]) {
    const guide = readFileSync(new URL('../docs/manual/' + file, import.meta.url), 'utf8');
    const start = guide.indexOf(first);
    assert.ok(start >= 0);
    const section = guide.slice(start).split(/\r?\n<a id=/)[0];
    assert.deepEqual([...section.matchAll(/^(\d+)\. /gm)].map(m => Number(m[1])), [1, 2, 3, 4, 5, 6]);
    for (const label of ['6 dB', '24 dB', '5 LU', '+10 LU', '**DAW**', '**TRACK**'])
      assert.ok(section.includes(label), file + ' missing ' + label);
  }
});
