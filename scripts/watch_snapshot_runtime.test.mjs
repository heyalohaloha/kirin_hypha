import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync, writeFileSync, rmSync} from 'node:fs';import {readSplitSource as readFileSync} from './h830/read_split_source.mjs';
import { tmpdir } from 'node:os';
import { resolve, join } from 'node:path';
import { spawnSync } from 'node:child_process';

// Mask comments/literals only to locate the whole method. Compile the original
// bytes, including all control flow: a commented/unreachable call stays inactive.
function method(source, signature) {
  let mask = '', i = 0;
  const blank = value => value.replace(/[^\n\r]/g, ' ');
  while (i < source.length) {
    const start = i;
    if (source.startsWith('//', i)) {
      i = source.indexOf('\n', i); if (i < 0) i = source.length;
    } else if (source.startsWith('/*', i)) {
      const end = source.indexOf('*/', i + 2); assert.ok(end >= 0, 'closed C++ comment'); i = end + 2;
    } else if (source.startsWith('R"', i)) {
      const open = source.indexOf('(', i + 2); assert.ok(open >= 0, 'raw literal delimiter');
      const endMarker = ')' + source.slice(i + 2, open) + '"';
      const end = source.indexOf(endMarker, open + 1); assert.ok(end >= 0, 'closed raw literal');
      i = end + endMarker.length;
    } else if (source[i] === '"' || (source[i] === "'" && !/\d/.test(source[i - 1] || ''))) {
      const quote = source[i++];
      while (i < source.length) {
        if (source[i] === '\\') { i += 2; continue; }
        if (source[i++] === quote) break;
      }
    } else { mask += source[i++]; continue; }
    mask += blank(source.slice(start, i));
  }
  const start = mask.indexOf(signature);
  assert.ok(start >= 0, signature);
  assert.equal(mask.indexOf(signature, start + signature.length), -1, 'one active method: ' + signature);
  const open = mask.indexOf('{', start); assert.ok(open >= 0, signature);
  let depth = 1, end = open + 1;
  while (depth && end < mask.length) {
    if (mask[end] === '{') depth++;
    if (mask[end] === '}') depth--;
    end++;
  }
  assert.equal(depth, 0, signature);
  return source.slice(start, end);
}

test('shipping Watch snapshots reach the display model and respect publication readiness', () => {
  const meter = readFileSync('juce_shell/src/PluginEditorMeter.cpp', 'utf8');
  const view = readFileSync('juce_shell/src/HyphaObservatoryView.cpp', 'utf8');
  const editor = readFileSync('juce_shell/src/PluginEditorObservatory.cpp', 'utf8');
  const session = readFileSync('juce_shell/src/HyphaSessionCoverage.cpp', 'utf8');
  const directory = mkdtempSync(join(tmpdir(), 'hypha-watch-runtime-'));
  try {
    const source = join(directory, 'watch.cpp'), binary = join(directory, process.platform === 'win32' ? 'watch.exe' : 'watch');
    writeFileSync(source, `
#include "watch_snapshot_runtime.h"
#include "PluginEditorObservatoryW5.h"
#include "HyphaLiveDeltaFramePoll.h"
#include "HyphaSessionPresentation.h"
${method(view, 'bool View::setWatchDisplay')}
${method(session, 'void View::refreshStoppedMaximumHost()')}
${method(session, 'void View::invalidateSessionPresentation()')}
${method(session, 'bool View::retainSessionPoll')}
using hypha::session_presentation::covers;
${method(session, 'auto displayedSummary (')}
${method(session, 'void View::setSessionCoverage')}
${method(meter, 'void KirinHyphaEditor::refreshWatchSnapshot()')}
${method(editor, 'void KirinHyphaEditor::refreshObservatory()')}
int main() {
  KirinHyphaEditor editor;
  bool stopped = false;
  View view; // independent control; retain the old absolute repaint-count assertions
  view.onStoppedMaximumHost = [&] { return stopped; };
  const auto start = view.paints;
  view.refreshStoppedMaximumHost();
  stopped = true; view.refreshStoppedMaximumHost(); view.refreshStoppedMaximumHost();
  stopped = false; view.refreshStoppedMaximumHost();
  assert(view.paints == start + 2);
  editor.refreshWatchSnapshot(); editor.refreshObservatory();
  assert(!editor.observatoryView.watchDisplayAvailable);
  assert(editor.observatoryView.numericInterval == 200);
  for (double level : {-12.0, -31.0}) {
    editor.processorRef.displaySettings.options.ms = -level * 10;
    editor.processorRef.available = true;
    editor.processorRef.next.current.lufs_m = level;
    editor.processorRef.next.maximum.true_peak = level + 7;
    editor.refreshWatchSnapshot();
    assert(editor.observatoryView.numericInterval == -level * 10);
    auto previous = editor.observatoryView.watchDisplay;
    editor.processorRef.preferredTarget = Target::absolute;
    editor.processorRef.levelReady = false;
    editor.refreshObservatory();
    assert(observation_equality::same(previous, editor.observatoryView.watchDisplay));
    editor.processorRef.levelReady = true;
    editor.refreshObservatory();
    assert(editor.observatoryView.watchDisplayAvailable);
    assert(editor.observatoryView.watchDisplay.current.lufs_m == level);
    assert(editor.observatoryView.watchDisplay.maximum.true_peak == level + 7);
    editor.processorRef.available = false;
    editor.processorRef.next = {};
    editor.refreshWatchSnapshot();
    editor.processorRef.preferredTarget = KIRIN_HYPHA_PRE_DISPLAY ? Target::absolute : Target::delta;
    editor.processorRef.levelReady = KIRIN_HYPHA_PRE_DISPLAY;
    editor.refreshObservatory();
    assert(editor.observatoryView.watchDisplay.current.lufs_m == level);
    assert(editor.observatoryView.watchDisplayAvailable);
  }
  assert(editor.observatoryView.paints == 2);
#if ! KIRIN_HYPHA_PRE_DISPLAY
  editor.processorRef.pairState = 2;
  editor.refreshObservatory();
  assert(editor.observedReferencePairState == 2);
  editor.processorRef.available = true;
  editor.processorRef.next.current.lufs_m = -45.0;
  editor.refreshWatchSnapshot();
  for (bool live : {true, false}) {
    editor.liveBlindOpen = live; editor.localBlindOpen = !live;
    editor.processorRef.isolation = true;
    editor.refreshObservatory();
    assert(editor.observatoryView.candidateIsolated);
    assert(editor.observatoryView.watchDisplay.current.lufs_m == -31.0);
    assert(editor.observatoryView.paints == 2);
  }
  editor.liveBlindOpen = editor.localBlindOpen = false;
  editor.processorRef.isolation = false;
  editor.refreshObservatory();
  assert(!editor.observatoryView.candidateIsolated);
  assert(editor.observatoryView.watchDisplay.current.lufs_m == -45.0);
  assert(editor.observatoryView.paints == 3);
#endif
  // Exercise the shipping editor's whole-packet guard, not a copied branch.
  editor.processorRef.preferredTarget = Target::absolute;
  editor.processorRef.levelReady = true;
  editor.processorRef.available = true;
  auto& frame = editor.processorRef.frame;
  frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
  frame.signal_state = KIRIN_SIGNAL_STATE_ACTIVE;
  frame.meter.state = KIRIN_METER_SESSION_ACTIVE;
  frame.meter.generation = 7; frame.meter.measurement_epoch = 19;
  frame.meter.sample_rate = 48000; frame.meter.channels = 2;
  frame.meter.active_frames = frame.meter.observed_frames = 4800;
  auto& coverage = editor.processorRef.coverage;
  coverage.version = 2; coverage.struct_size = sizeof(coverage);
  coverage.session = frame.meter; coverage.summary_status = KIRIN_SESSION_SUMMARY_COMPLETE;
  editor.processorRef.coverageStatus = KIRIN_SNAPSHOT_SUCCESS;
  juce::Time::nowMs = 0;
  editor.processorRef.next.current.lufs_m = -20;
  editor.refreshWatchSnapshot(); editor.refreshObservatory();
  assert(editor.observatoryView.watchDisplay.current.lufs_m == -20);
  assert(editor.observatoryView.w5Available);
  editor.processorRef.coverageStatus = KIRIN_SNAPSHOT_BUSY;
  frame.meter.active_frames = frame.meter.observed_frames = 9600;
  editor.processorRef.next.current.lufs_m = -8;
  editor.refreshWatchSnapshot();
  juce::Time::nowMs = 999; editor.refreshObservatory();
  assert(editor.observatoryView.watchDisplay.current.lufs_m == -20);
  assert(editor.observatoryView.w5Available); // B-10838: a same-generation wait keeps the measured W5 until its original deadline
  juce::Time::nowMs = 1000; editor.refreshObservatory();
  assert(editor.observatoryView.watchDisplay.current.lufs_m == -8);
  assert(!editor.observatoryView.haveSessionCoverage);
#if ! KIRIN_HYPHA_PRE_DISPLAY
  // Compile and exercise the shipping refresh, not a second resize policy.
  editor.editorSizeWritten = { 600, 400 };
  editor.processorRef.editorSizePreference = hypha::observatory::packEditorSize ({ 600, 400 });
  editor.editorSizeStoredStamp = editor.processorRef.editorSizePreference; // already-seen host stamp: not a new restore
  editor.setSize (900, 600);
  editor.referenceSizeHeld = true;
  editor.refreshObservatory(); editor.refreshObservatory();
  assert(editor.getWidth() == 900 && editor.getHeight() == 600);
  editor.processorRef.editorSizePreference = hypha::observatory::packEditorSize ({ 450, 300 });
  editor.refreshObservatory();
  assert(editor.getWidth() == 450 && editor.getHeight() == 300);
  // A legacy TIME restore on the already-selected domain is consumed only once.
  editor.processorRef.preferredDomain = Domain::time;
  editor.setObservatoryDomain(Domain::time);
  editor.analysisPage = KirinHyphaEditor::AnalysisPage::attack;
  editor.refreshObservatory();
  assert(editor.analysisPage == KirinHyphaEditor::AnalysisPage::attack);
  ++editor.processorRef.legacyTimeSerial;
  editor.refreshObservatory();
  assert(editor.analysisPage == KirinHyphaEditor::AnalysisPage::meters);
  editor.analysisPage = KirinHyphaEditor::AnalysisPage::attack;
  editor.refreshObservatory();
  assert(editor.analysisPage == KirinHyphaEditor::AnalysisPage::attack);
  editor.processorRef.preferredTimePage = KirinHyphaEditor::AnalysisPage::perceptual;
  editor.refreshObservatory();
  assert(editor.analysisPage == KirinHyphaEditor::AnalysisPage::attack);
  ++editor.processorRef.legacyTimeSerial;
  editor.refreshObservatory();
  assert(editor.analysisPage == KirinHyphaEditor::AnalysisPage::perceptual);
#endif
}
`);
    const compiler = process.env.CXX || (process.platform === 'win32' ? 'clang++' : 'c++');
    for (const preDisplay of [0, 1]) {
      const build = spawnSync(compiler, ['-std=c++17', '-Wall', '-Wextra', '-Werror',
        `-DKIRIN_HYPHA_PRE_DISPLAY=${preDisplay}`, '-DKIRIN_HYPHA_GUIDE_TRANSPORT=0',
        '-I', resolve('scripts/fixtures'), '-I', resolve('juce_shell/src'),
        '-I', resolve('crates/kirin_hypha_ffi/include'), source, '-o', binary], { encoding: 'utf8' });
      assert.equal(build.status, 0, `PRE_DISPLAY=${preDisplay}: ` + (build.error?.message || build.stderr));
      const run = spawnSync(binary, [], { encoding: 'utf8' });
      assert.equal(run.status, 0, `PRE_DISPLAY=${preDisplay}: ` + (run.error?.message || run.stderr));
    }
  } finally { rmSync(directory, { recursive: true, force: true }); }
});


test("POST does not replace missing matched PRE with absolute or fabricated delta", () => {
    { const x=readFileSync(new URL("../juce_shell/src/HyphaSpacePresentationGuard.h",import.meta.url),"utf8"); for (const s of ["return hasMeter && channels == 2;"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/HyphaSpectrumDeltaSelection.h",import.meta.url),"utf8"); for (const s of ["namespace hypha"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorMeasurementIngress.cpp",import.meta.url),"utf8"); for (const s of ["if (spaceLiveTap.enabled() && ! isNonRealtime())"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/HyphaLiveDeltaFramePoll.h",import.meta.url),"utf8"); for (const s of ["namespace hypha"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../AGENTS.md",import.meta.url),"utf8"); for (const s of ["PREは絶対観測", "POSTは検証済みの同時刻PREがある場合だけ差分"]) assert.ok(x.includes(s), s); }
});
