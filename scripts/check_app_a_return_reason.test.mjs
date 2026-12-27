import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

test('normal DAW return gates recovery copy without changing APP access', () => {
  const read = file => readFileSync(new URL('../juce_shell/src/' + file, import.meta.url), 'utf8');
  const source = read('HyphaReferenceAppEntry.h');
  const ja = read('HyphaJapaneseReference.cpp') + read('HyphaJapaneseAppReasonEntries.h');
  const reasons = source.slice(source.indexOf('case Reason::permission:'), source.indexOf('case Reason::none: case Reason::returned:'));
  for (const reason of ['permission','protectedAudio','closed','windowsOutputInvalidated','helperExited',
    'deadline','startFailure','hostRateChanged','captureUnavailable','level','noSignal','owner']) {
    const found = reasons.match(new RegExp('case Reason::' + reason + ':[\\s\\S]*?(?=case Reason::|$)'));
    assert.ok(found && found[0].includes('returningToDaw()'), reason);
    for (const [, text] of found[0].matchAll(/"([^"]+)"/g))
      assert.ok(ja.includes('"' + text + '"'), text);
  }
  // The output device reason reads the same in both states; the wait for the DAW is added after it.
  assert.match(reasons, /case Reason::outputDeviceChanged:\s*return hypha::i18n::tr \("The Mac output device changed\."\);/);
  assert.match(source, /state\.reason == Reason::outputDeviceChanged\)\)\s*appDetail \+= " " \+ hypha::i18n::tr \("Wait for normal DAW output before comparing again\."\);/);
  // v33z161 (N935) moved the return gate into the shared read-only helper and added
  // recovery without a confirmed A output, so the painted button and send() agree.
  const control = read('app_compare/PostHelperRefControl.h');
  assert.match(source, /bool returningToDaw\(\) const noexcept\s*\{\s*return app_compare::showsAppReturnPending \(state\);\s*\}/);
  assert.match(control, /return view\.awaitingAOutput \|\| view\.pendingReturnEpoch != 0 \|\| view\.localDawOutputPending\s*\|\| \(view\.phase == Phase::recovering && ! view\.aOutputConfirmed\);/);
  assert.match(source, /returningToDaw\(\) && \(action == Action::choose \|\| action == Action::change\s+\|\| action == Action::start \|\| action == Action::listenApp/);
  assert.match(reasons, /Protected audio cannot be compared/);
  const paint = read('HyphaReferenceAppEntryPaint.h');
  const appJa = read('HyphaJapaneseReferenceAbcv.cpp');
  assert.match(paint, /case Reason::appListFailed: return "App list could not load"/);
  assert.match(paint, /case Reason::noEligibleAppListed: return "No app listed"/);
  assert.match(paint, /why == Reason::noEligibleAppListed \? "Open an app here, then press APP\."/);
  const display = read('app_compare/AppMatchPresentation.h');
  assert.match(display, /activeReturnDisplayKey [^{]+\{[^}]*if \(state\.localDawOutputPending \|\| \(state\.pendingReturnEpoch != 0[\s\S]*if \(transport == DawPlaybackView::stopped\) return "Start DAW playback\.";/);
  const pendingOurs = paint.indexOf('if (const auto* key = app_compare::activeReturnDisplayKey (state, dawPlayback))');
  assert.ok(pendingOurs >= 0 && pendingOurs < paint.indexOf('case Reason::appListFailed'));
  assert.match(paint.slice(pendingOurs), /^[^\n]+\n\s*return message \(tr \(key\)\);/);
  const status = read('app_compare/AppMatchPresentation.h');
  assert.match(status, /if \(transport == DawPlaybackView::unknown && ! state\.hostLive\) return "Check DAW playback and output";\s*return "Waiting for DAW output";/);
  const pending = paint.indexOf('app_compare::activeReturnDisplayKey (state, dawPlayback)');
  const failure = paint.indexOf('app_compare::replacementFailureKey (state.replacementFailure)');
  assert(pending >= 0 && pending < failure && failure < paint.indexOf('case Reason::appListFailed'));
  assert.match(paint, /activeReturnDisplayKey \(state, dawPlayback\)\)\s*return message \(tr \(key\)\);/);
  assert.match(source, /replacementFailureKey \(state.replacementFailure\)[\s\S]*app.setTooltip \(appDetail\);/);
  // The spoken name always starts with the button's word; a lost route names the next step only.
  assert.match(source, /app\.setTitle \(i18n::tr \("APP: %1"\)\.replace \("%1", anew != nullptr \? i18n::tr \(anew\) : appDetail\)\);/);
  assert.match(source, /auto appDescription = appDetail;/);
  assert.ok(ja.includes('{ "APP: %1", u8"APP：%1" }'));
  for (const text of ['App list could not load', 'No app listed', 'Open an app here, then press APP.'])
    assert.ok(appJa.includes('"' + text + '"'));

  assert.doesNotMatch(reasons, /enable.*capture.*daemon|disable.*protection/i);
});

test('retired recording commands do not return through the comparison menu',()=>{
 const read=f=>readFileSync(new URL('../juce_shell/src/'+f,import.meta.url),'utf8');
 for (const f of ['PluginEditorOperations.cpp','PluginEditorMenu.cpp','CandidateCompareMenu.h','PluginEditorLiveCompare.cpp']) {
  assert.doesNotMatch(read(f),/addItem[^\n]*(?:"KEEP"|"ALL KEEP"|"START RECORD")/,f);
 }
 const detail=read('HyphaJapaneseMenus.cpp');
 assert.match(detail,/Open the PRE list again\./);
});
