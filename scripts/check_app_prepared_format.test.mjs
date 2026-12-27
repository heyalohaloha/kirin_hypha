import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';

const read = file => readFileSync(new URL('../juce_shell/' + file, import.meta.url), 'utf8');
const post = file => read('src/app_compare/' + file);

test('same-rate prepares fence native APP on both platforms and describe a prepare accurately', () => {
  const win = post('PostAppWinProductOwner.h');
  assert.match(win, /host\.hostFormatGeneration != armedHostGeneration/);
  assert.match(win, /nativeFormat \(host\.hostRateHz\)/);
  assert.doesNotMatch(read('src/PluginProcessorService.cpp'), /getSampleRate\(\)/);
  assert.match(post('PostAppWinCapture.cpp'), /#include "PostAppWinCapture\.cpp\.inc"/);
  assert.match(post('PostAppWinCapture.cpp.inc'), /armQuiescent \(format, epoch, true, hostGeneration\)/);
  assert.match(read('src/PluginProcessorAudition.cpp'), /twoMix, preparedFormat\.generation/);
  const translations = read('src/HyphaJapaneseReference.cpp');
  assert.match(translations, /DAWが音声処理を再開しました。" \}/);
  assert.match(translations, /DAWが音声処理を再開しました。通常のDAW出力が戻るのを待っています。/);
  for (const file of ['HyphaReferenceAppEntry.h', 'HyphaJapaneseReference.cpp']) {
    const source = read('src/' + file);
    assert.doesNotMatch(source, /DAW sample rate changed/);
    assert.match(source, /The DAW restarted audio processing\./);
    assert.match(source, /The DAW restarted audio processing\. Waiting for normal DAW output\./);
  }
});

test('continuous APP exercises the real meter, cancellation, and offscreen panel without an export path', () => {
  const queue = read('tests/PostAppFirstMatchQueueTest.h');
  const output = read('tests/AppCompareRefOutputTest.cpp');
  assert.match(queue, /64, 128, 256, 512, 1024, 2048/);
  assert.match(queue, /owner\.observeCaptureReady/);
  assert.match(queue, /worker\.service/);
  const rematch = output.slice(output.indexOf('bool dawRematch'), output.indexOf('bool uiEpochRead'));
  assert.match(rematch, /worker\.service/);
  assert.doesNotMatch(rematch.slice(rematch.indexOf('requestExistingMatch')), /queue->consume|publishMatch/);
  assert.match(read('tests/MacAppPickerAccessibilityTest.mm'), /observeChoiceCancelled/);
  const panel = read('tests/AppCompareRefProcessorTest.h');
  assert.ok(panel.indexOf('const auto writePreview') >= 0);
  assert.ok(panel.indexOf('if (output.isEmpty()) return') > panel.indexOf('const auto writePreview'));
});

test('Reference metric demand and reads use the same prepared whole-Hz format', () => {
  const display = read('src/PluginProcessorDisplayState.cpp');
  assert.doesNotMatch(display, /getSampleRate\(\)/);
  assert.equal(display.match(/preparedMetricFormat \(handleLock, preparedFormat, formatChangeHeld,/g)?.length, 2);
  assert.match(read('src/HyphaPreparedMetricFormat.h'), /ScopedTryLock[\s\S]*?format\.sampleRate[\s\S]*?format\.generation[\s\S]*?std::floor \(hz\)[\s\S]*?format\.channelRoles\.size/);
});

test('narrow APP status wraps the whole prepare or timeout message, including the wait for A', () => {
  const paint = read('src/HyphaReferenceAppEntryPaint.h');
  assert.match(paint, /if \(why == Reason::hostRateChanged \|\| why == Reason::deadline \|\| why == Reason::helperOutdated\)\s*return message \(app.getTooltip\(\)\);[\s\S]*?const auto reasonHeading/);
  assert.match(paint, /const auto message = [\s\S]*?shownWrappedHeight/);
});
