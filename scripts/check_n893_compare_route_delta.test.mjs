import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import test from 'node:test';

// Private source comparison only: no UI, DAW, PCM output, hidden assignment or
// qualification. By default compare the pinned commits; override current with a
// reviewed commit when reusing this audit for a later one.
const baseline = process.env.HYPHA_N893_BASE ?? '5c2f9bb7d';
const current = process.env.HYPHA_N893_CURRENT ?? 'bbca5b0cbbc59b138191a027cc1c06ea643776ed';
const repo = process.env.HYPHA_N893_REPO ?? process.cwd();
const git = (...args) => execFileSync('git', ['-C', repo, ...args], {encoding: 'utf8'});
const src = (file, ref = current) => git('show', ref + ':juce_shell/src/' + file);
const rootFile = (file, ref = current) => git('show', ref + ':' + file);
const includes = (source, ...parts) => {
    for (const part of parts) assert.ok(source.includes(part), part);
};
const strictlyOrdered = (source, first, second) => {
    const firstAt = source.indexOf(first);
    const secondAt = source.indexOf(second);
    return firstAt >= 0 && secondAt >= 0 && firstAt < secondAt;
};
const revealSuppression = 'suppressUnavailableAction (screen.instruction)';
const revealVoting = 'if (screen.votingComplete)';

test('ordered route checks reject absent, out-of-order, or collapsed anchors', () => {
    const order = (source) => strictlyOrdered(source, revealSuppression, revealVoting);
    assert.equal(order(revealSuppression + '\n' + revealVoting), true);
    assert.equal(order(revealVoting + '\n' + revealSuppression), false);
    assert.equal(order(revealVoting), false);
    assert.equal(order(revealSuppression), false);
    assert.equal(order(''), false);
    assert.equal(strictlyOrdered(revealSuppression, revealSuppression, revealSuppression), false);
});

const section = (source, title, next) => {
    const start = source.indexOf(title);
    const end = next ? source.indexOf(next, start + title.length) : source.length;
    assert.ok(start >= 0 && end > start, title);
    return source.slice(start, end);
};

test('the 13-commit window leaves the ordinary press, common processor and physical output sources untouched', () => {
    const anchorFiles = [
        'PluginEditorCompareActions.cpp', 'PluginProcessorLiveCompare.cpp', 'PluginEditorLiveCompare.cpp',
        'PluginEditorLiveCompareAuto.cpp', 'PluginEditorBlindActions.cpp', 'PluginEditorLiveBlind.cpp',
        'PluginProcessorLiveBlind.cpp', 'PluginProcessorBlindPreference.cpp', 'CandidateCompareMenu.h',
        'live_compare/CandidateProcessorControl.h', 'PluginProcessorAudition.cpp',
        'PluginProcessorLiveCompareRealtime.cpp', 'ProcessorAudioCallback.h', 'PluginProcessorPrecision.cpp',
        'HyphaObservatoryLiveCompare.cpp', 'HyphaBlindScreen.cpp', 'HyphaLiveBlindComponent.cpp',
        'live_compare/LiveBlindSession.h',
    ];
    for (const file of anchorFiles) assert.equal(src(file), src(file, baseline), file);
    const commits = git('rev-list', '--count', baseline + '..' + current).trim();
    if (!process.env.HYPHA_N893_CURRENT && !process.env.HYPHA_N893_BASE) assert.equal(commits, '13');
});

test('POST LISTEN selections, match and follow are requests; output remains owned by the callback', () => {
    const shell = src('PluginEditorLiveCompare.cpp');
    includes(shell, 'requestListenStart ()', 'requestListenSelect (pre)', 'requestListenMatch ()', 'requestListenEnd ()');
    const route = src('PluginEditorCompareActions.cpp');
    includes(route, 'processorRef.startLiveCompare (waited, true)', 'processorRef.selectLiveComparePre (pre)',
        'setLiveCompareMatchOn (status.matchOff', 'chooseLiveCompareFollow()');
    const auto = src('PluginEditorLiveCompareAuto.cpp');
    includes(auto, 'liveCompareStatus()', 'followLiveCompareGain');
    const actual = src('PluginProcessorLiveCompareRealtime.cpp');
    includes(actual, 'role == Role::Pre', 'processCandidateReceiver (*ring, block, buffer',
        'liveCompare.postLevel.apply (buffer.getArrayOfWritePointers()',
        'liveCompare.gainReceipt.store (revision', 'liveCompare.preAudible.store (report.preAudible');
});

test('logical END, A/B drain and physical RETURN remain distinct; prepared jobs cannot count on a toast alone', () => {
    const entry = src('CandidateCompareMenu.h');
    includes(entry, 'confirmCandidateCompare', 'restoreOrPairTicket()', 'startCandidateCompare (');
    const processorEnd = src('PluginProcessorLiveBlind.cpp');
    includes(processorEnd, 'endCandidateCompare()', 'liveCompare.completion.request()');
    const quiet = src('PluginProcessorLiveCompareRealtime.cpp');
    includes(quiet, 'quietReturned', 'liveCompare.postLevel.riseAtOnce', 'liveCompare.completion.observe (finishToken');
    const candidate = src('live_compare/CandidateProcessorControl.h');
    includes(candidate, 'returnObserver', 'transfer.released.store (token', 'state.returning.exchange (true');
    const returning = src('PluginEditorCompareActions.cpp');
    includes(returning, 'if (returnReferenceLevelIfHeld())', 'processorRef.returnLiveComparePostToNormal()');
});

test('rendered audio is distinguished from selection and reveal is owned by the current processor receipt', () => {
    const actual = src('PluginProcessorLiveCompareRealtime.cpp');
    includes(actual, 'report.audibleSource == requested', 'observe (blindCommand, hearingActual, false)',
        'observeAnswer (blindCommand', 'hearingBounded');
    const processor = src('PluginProcessorBlindPreference.cpp');
    const answer = section(processor, 'KirinHyphaProcessorBase::acceptLiveBlindPreference',
        'KirinHyphaProcessorBase::nextLiveBlindPreferenceRound');
    includes(answer, 'generation != liveCompare.blindPreparation', '!currentBlindReceipt (liveCompare)',
        'acceptPreference (source, epoch, liveCompare.blindAnswerPosition())');
    const reveal = section(processor, 'KirinHyphaProcessorBase::revealLiveBlindPreference',
        'KirinHyphaProcessorBase::liveBlindApprovedPreferenceGain');
    includes(reveal, 'generation != liveCompare.blindPreparation', '! currentBlindReceipt (liveCompare)',
        'revealPreference (epoch, liveCompare.blindAnswerPosition())');
});

test('the v33z87 change is advice-only; an unanswered round still cannot map the source buttons', () => {
    const name = 'HyphaLiveBlindPreference.cpp';
    const title = 'screen.revealEnabled = memory->preference.canReveal() && current.trial.hasCurrentRevealCredit();';
    const before = src(name, baseline);
    const after = src(name);
    includes(before, title);
    includes(after, title, 'currentRoundAnswered()', 'juce::String ("SOURCE 1")', 'juce::String ("SOURCE 2")');
    const afterReveal = section(after, title, 'screen.guessShown = true');
    assert.ok(strictlyOrdered(afterReveal, revealSuppression, revealVoting),
        'both reveal anchors must be present; suppress unavailable action before voting completion');
    const ja = src('HyphaJapaneseBlind.cpp');
    includes(ja, 'Answer once and hear both current sides to reveal', '1回以上回答し、今の両方を聴くと結果を表示できます');
});

test('SAVE IMAGE is separately owned by the current RESULT; the platform chooser is not audio or release', () => {
    const entry = src('HyphaLiveBlindComponent.cpp');
    includes(entry, 'if (! screen().saveImageShown) return;', 'imageOpeningStands (opening)',
        'current.generation == imageGeneration && current.trial.epoch == imageEpoch',
        'renderShared (sheet->facts())', 'notReplaced', 'warnAboutOverwriting', '#if JUCE_WINDOWS');
    const editor = src('PluginEditorLiveBlind.cpp');
    includes(editor, 'liveBlindView.onResultOwner', 'status.trial.revealed && !status.trial.invalidated');
    const core = src('HyphaBlindScreen.cpp');
    includes(core, 'revealHadFocus', 'focusResultSaveOrEnd()', 'saveImage.onClick');
});

test('ordinary PCM and explicit heartbeat callers retain their shapes; malformed nonempty data is not liveness', () => {
    const path = 'crates/kirin_hypha_ffi/src/pcm_push_ffi.rs';
    const before = rootFile(path, baseline);
    const after = rootFile(path);
    includes(before, 'if len == 0 || interleaved.is_null()');
    includes(after, 'if num_frames == 0', '*len != 0', '!interleaved.is_null()', 'pending_capture_valid.store(false',
        'pending_record_valid.store(false', 'malformed_nonempty_pcm_is_not_a_zero_frame_heartbeat');
    assert.ok(strictlyOrdered(after, 'if num_frames == 0', 'std::slice::from_raw_parts'));
    const feed = src('ProcessorAudioCallback.h');
    includes(feed, 'feedMeasurementInput (buffer', 'feedNoMeasurement ((uint32_t) numCh)',
        'processComparisonPaths (buffer, processClock');
});

test('the new footer geometry and MEASURE-only prose styling do not change the footer action handlers', () => {
    const notices = src('HyphaFooterNoticeFont.h');
    includes(notices, 'MENU > LISTEN.', 'usesMeasureProse', 'text == "Measurement result saved locally"');
    const layout = src('HyphaObservatoryViewLayout.cpp');
    includes(layout, 'const auto measureStrip = folded && measurePanelVisible()', 'layoutFooterActions (footerActions)');
    const editor = src('PluginEditor.cpp');
    includes(editor, 'setFoldedLevelNoticeHeight', 'shown = shown && ! localBlindOpen && ! liveBlindOpen');
    const measure = src('HyphaObservatoryMeasure.h');
    includes(measure, 'selectedDomain == Domain::measure && role == Role::post');
    const cmake = rootFile('juce_shell/cmake/ListenTextLayoutTests.cmake');
    includes(cmake, 'kirin_listen_text_layout_footer', 'kirin_listen_text_layout_blind_image',
        'kirin_listen_text_layout_blind_trial_${shard}');
});
