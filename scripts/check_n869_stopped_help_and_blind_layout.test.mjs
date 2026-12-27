import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
const file=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
const src='juce_shell/src/';
const fixtures='juce_shell/tests/';
const decode=x=>JSON.parse('"'+x+'"');

test('all tested stopped-help statuses have actionable EN and a distinct concise JA entry',()=>{
  const native=file(fixtures+'Owner1700RegressionUi.h');
  // v33z157 (N932) put a compact-text loop first; use the loop that checks blockText.
  const loop=native.split('for (const auto* code : {').slice(1)
    .find(part=>/^[^}]*\}\)\s*\{\s*const auto en = MeasureLayout::blockText \(code\);/.test(part));
  assert.ok(loop,'blockText loop');
  const codes=[...loop.split('})')[0].matchAll(/"(BLOCKED [^"]+)"/g)].map(m=>m[1]);
  assert.equal(codes.length,49);
  const layout=file(src+'measure/MeasureLayout.h').split('static juce::String blockText')[1].split('// An empty product status')[0];
  const words=new Map();
  for (const item of layout.matchAll(/if \(([^;]+?)\)\s*return (?:juce::String::fromUTF8 \()?(?:u8)?"((?:[^"\\]|\\.)*)"\)?;/g))
    for (const code of item[1].matchAll(/code == "([^"]+)"/g))
      words.set(code[1],decode(item[2]));
  // Same precedence as HyphaJapaneseCatalog.h for these particular keys.
  const catalog=new Map();
  for (const f of ['HyphaJapaneseObservatory.cpp','HyphaJapaneseMeasureStops.cpp'])
    for (const m of file(src+f).matchAll(/\{\s*(?:u8)?"((?:[^"\\]|\\.)*)"\s*,\s*u8"((?:[^"\\]|\\.)*)"\s*\}/g)) {
      const key=decode(m[1]);
      if (!catalog.has(key)) catalog.set(key,decode(m[2]));
    }
  const errors=[];
  assert.equal(words.size,74); // includes BLOCKED PRE NOT RUNNING, BLOCKED MUTES LEFT and the two no-PRE guides
  assert.ok(words.has("BLOCKED MUTES LEFT"));
  for (const code of words.keys()) {
    const en=words.get(code); const ja=catalog.get(en);
    if (!en || en.startsWith('BLOCKED') || !ja || ja===en || !/[ぁ-んァ-ン一-龯]/.test(ja) || ja.startsWith('BLOCKED'))
      errors.push(code+': '+(ja??'missing JA'));
  }
  assert.deepEqual(errors,[]);
  for(const code of ['BLOCKED REAPER AU DEVICE SOURCE','BLOCKED SONAR DEVICE BUFFER','BLOCKED BUFFER SOURCE'])
    assert.ok(catalog.get(words.get(code)).split('\n').length<=2,code+' narrow status lines');
  for (const [code,action] of [
    ['BLOCKED SONAR DEVICE BUFFER','デバイスの設定'],['BLOCKED REAPER AU DEVICE SOURCE','Audio > Device'],
    ['BLOCKED AAX NO RECENT PROCESSING','Dynamic Plugin Processing'],['BLOCKED MODE','測定計画']])
    assert.ok(catalog.get(words.get(code)).includes(action),code);
});
test('narrow final-vote layout supplies a live fixture, also checks a missing receipt, and keeps the true final condition',()=>{
  const h=file(fixtures+'BlindTrialLayoutContractTest.h');
  assert.match(file(fixtures+'BlindPreferenceComponentTest.h'),/#include "BlindPreferenceRevealContract\.h"/);
  const harness=file(fixtures+'BlindPreferenceRevealContract.h');
  assert.match(harness,/status.stage = live_compare::BlindStage::active;[\s\S]*void heard \(int mask\) \{ status.trial.played = mask; publish\(\); \}/);
  assert.match(h,/for \(int vote = 0; vote < votes; \+\+vote\) \{ h.heard \(3\); h.choose \(1\); \}/);
  assert.match(h,/h.status.trial.active = true;\s*h.heard/);
  assert.match(h,/finalVote && width == 300[\s\S]+h.status.trial.active = false;[\s\S]+!reveal->isEnabled\(\) && !h.view.screen\(\).revealEnabled[\s\S]+h.status.trial.active = true/);
  assert.match(h,/reveal->isVisible\(\) && reveal->isEnabled\(\)[\s\S]+!voteQuestion->isVisible\(\)[\s\S]+!progress->isVisible\(\)/);
  assert.match(h,/shownWrappedHeight \(instruction->getText\(\), instruction->getFont\(\), body.getWidth\(\)\)[\s\S]*?mandatory final instruction fully fits/);
  assert.match(file(src+'HyphaLiveBlindPreference.cpp'),/revealEnabled = memory->preference.canReveal\(\) && current.trial.hasCurrentRevealCredit\(\)/);
});


test("source fit contract covers bilingual real stopped messages at the three editor widths", () => {
    { const x=readFileSync(new URL("../juce_shell/tests/MeasureStopReasonWrapContract.h",import.meta.url),"utf8"); for (const s of ["BLOCKED SONAR DEVICE BUFFER", "BLOCKED CUBASE DEVICE BUFFER", "BLOCKED LOGIC ROUTE", "BLOCKED AU LOGIC STOPPED CALLBACK", "BLOCKED REAPER DEVICE BUFFER", "{ 300, 600, 900 }", "i18n::Language::english, i18n::Language::japanese", "rows.height() > room.getHeight()", "clean (rows.lines.joinIntoString ({})) != clean (text)"]) assert.ok(x.includes(s), s); }
});


test("SPACE only shows stereo numbers with true stereo input and keeps live trace without decorative grid", () => {
    { const x=readFileSync(new URL("../juce_shell/src/HyphaSpacePresentationGuard.h",import.meta.url),"utf8"); for (const s of ["return hasMeter && channels == 2;", "! haveFormat || channels == 0 || channels == 2"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../crates/kirin_measure/src/stereo_meter.rs",import.meta.url),"utf8"); for (const s of ["pub balance_state: BalanceState", "pub correlation: Option<f64>", "pub mono_sum_db: MonoSumBands"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/HyphaSpacePainter.cpp",import.meta.url),"utf8"); for (const s of ["namespace hypha"]) assert.ok(x.includes(s), s); }
    assert.doesNotMatch(readFileSync(new URL("../juce_shell/src/HyphaSpacePainter.cpp",import.meta.url),"utf8"), /drawVerticalLine|drawHorizontalLine/);
});


test("N1058 BLIND tooltip uses current language for both startup and report copy", () => {
    { const x=readFileSync(new URL("../juce_shell/src/HyphaObservatoryViewFooter.cpp",import.meta.url),"utf8"); for (const s of ["i18n::tr (\"Finish Record before PRE / POST Blind\")", "i18n::tr (live_compare_ui::realtimeBounceNotice)", "localBlindButton.setTooltip (blindHelp)"]) assert.ok(x.includes(s), s); }
    assert.doesNotMatch(readFileSync(new URL("../juce_shell/src/HyphaObservatoryViewFooter.cpp",import.meta.url),"utf8"), /localBlindButton.setTooltip \(recordActive/);
});
