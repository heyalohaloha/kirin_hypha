import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, existsSync } from 'node:fs';
import { join } from 'node:path';
import { spawnSync } from 'node:child_process';
const files = Object.fromEntries([
  'HyphaReferenceAppEntry.h', 'HyphaReferenceAppEntryPaint.h', 'HyphaReferenceAppEntryMenu.h',
  'HyphaReferenceAppButtonText.h', 'HyphaReferenceAppNameLine.h', 'HyphaJapaneseAppReasonEntries.h', 'HyphaJapaneseReference.cpp',
  'HyphaJapaneseMeasureStops.cpp', 'measure/AutoInventoryPainter.cpp', 'measure/MeasureLayout.h',
  'app_compare/AppMatchStatusCopy.h', 'app_compare/AppMatchPresentation.h',
].map(file=>[file, readFileSync(join('juce_shell/src',file),'utf8')]));
const App=files['HyphaReferenceAppEntry.h'];
const Paint=files['HyphaReferenceAppEntryPaint.h'];
const Menu=files['HyphaReferenceAppEntryMenu.h'];
const Rail=files['HyphaReferenceAppButtonText.h'];
const Copy=files['app_compare/AppMatchStatusCopy.h'];
const Present=files['app_compare/AppMatchPresentation.h'];
const Layout=files['measure/MeasureLayout.h'];
const JA=files['HyphaJapaneseReference.cpp'];
const MeasureJA=files['HyphaJapaneseMeasureStops.cpp'];
const EN=readFileSync('docs/manual/reference.md','utf8');
const reason=files['HyphaJapaneseAppReasonEntries.h'];
const runner=readFileSync('scripts/test_release_source.sh','utf8');

test('N1601: displayed name on active rail and menu comes from same currently delivered snapshot', ()=>{
  assert.match(App,/selectedAppName\(\) const\s*\{\s*const auto oneLine = oneLineAppDisplayName \(state\.selectedName\);\s*const auto\* first = oneLine\.data\(\)/);
  assert.match(App,/state = snapshot;/);
  assert.match(Rail,/chosen = side == 1 \? selectedAppName\(\)/);
  assert.match(Menu,/compareMenuItems \(selectedAppName\(\), mayRematch\(\), state\.twoMix && ! returningToDaw\(\)\)/);
});
test('N1601: cancellation keeps the comparison, with each platform\'s own condition', ()=>{
  assert.match(EN,/Canceling \*\*Choose another app\*\*[^\n]*This applies on Mac while levels are being matched or the comparison is playing, and on Windows after a completed level match\./);
  assert.match(EN,/if it is still active; the source changes only after you choose an app/);
});
test('N1602: long name shortening is optional and distinct from actual no-name fallback, no synthesis of old label', ()=>{
  assert.match(Paint,/if \(name\.isEmpty\(\)\) name = "APP"/);
  assert.match(Paint,/if \(font.getStringWidth \(text\) <= usable\) return text;/);
  assert.match(Paint,/name\.substring \(0, n\)\.trimEnd\(\) \+ juce::String::fromUTF8 \("…"\)/);
  assert.match(Rail,/chosen\.isNotEmpty\(\) \? chosen : juce::String \("APP"\)/);
});
test('N1602: actual name selected only from current bounded string; long menu/tooltip not printed as failure', ()=>{
  assert.match(App,/std::find \(first, first \+ oneLine\.size\(\), '\\0'\)/);
  const oneLine=files['HyphaReferenceAppNameLine.h'];
  assert.match(oneLine,/std::array<char, size> result \{\}/);
  assert.match(oneLine,/at < size && source\[at\] != 0/);
  assert.match(oneLine,/result\[used\+\+\] = source\[at\+\+\]/);
  assert.match(App,/name\.isNotEmpty\(\) \? name : hypha::i18n::tr \("Listen to APP\."\)/);
  assert.match(App,/app\.setTooltip \(appDetail\);[\s\S]*?app\.setTitle \(i18n::tr \("APP: %1"\)\.replace \("%1", anew != nullptr \? i18n::tr \(anew\) : appDetail\)\);/);
});
test('N1603: only already-confirmed output change has the compact specific wording', ()=>{
  assert.match(Paint,/case Reason::outputDeviceChanged: return "Mac output device changed";/);
  assert.ok(reason.includes('{ "Mac output device changed", u8"Macの出力装置が変わりました" }'));
  assert.match(App,/case Reason::outputDeviceChanged:[\s\S]{0,210}The Mac output device changed\./);
});
test('N1603: unknown and timing cases keep distinct text and waiting precedes suggestions', ()=>{
  assert.match(Paint,/case Reason::owner: return "Comparison interrupted"/);
  assert.match(Paint,/case Reason::deadline: return "Comparison timed out"/);
  assert.ok(Paint.indexOf('activeReturnDisplayKey (state, dawPlayback)') < Paint.indexOf('case Reason::outputDeviceChanged'));
});
test('N1604: missing playback evidence, received input, and explicit stop remain separate', ()=>{
  const started = Copy.slice(Copy.indexOf('constexpr const char* dawMatchInputKey'), Copy.indexOf('// Editor-only history'));
  assert.match(started,/if \(input \|\| completedWindows >= matchWindowTicks\) return nullptr;/);
  assert.match(started,/DawPlaybackView::stopped\) return "Play the DAW"/);
  assert.match(started,/DawPlaybackView::unknown\) return "Check DAW playback and input"/);
  assert.match(started,/No DAW audio detected for matching/);
});
test('N1604: a pending return must not become measured or auto-resume from ordinary waiting display', ()=>{
  assert.match(Present,/if \(transport == DawPlaybackView::stopped\) return "Start DAW playback\.";/);
  assert.match(Present,/\|\| showsAppReturnPending \(state\)/);
  assert.match(Copy,/showsAppReturnPending \(s\) \|\| s\.matchPaused/);
  assert.doesNotMatch(Paint,/Play the DAW to continue/);
});
test('N1605: missing native runner names fail before any build or cleanup', ()=>{
  const result=spawnSync('/bin/bash',['scripts/test_release_source.sh','--phase','native2'],{
    env:{ ...process.env, PATH:'/usr/bin:/bin', CXX:'c++'}, encoding:'utf8',
  });
  assert.equal(result.status,127);
  assert.match(result.stderr,/release-source phase native2: required tool\(s\) missing from PATH: .*cmake.*cargo.*ctest.*node/);
  assert.equal(result.stdout,'');
});
test('N1605: dry plan skips dependency checks and the existing cleanup', ()=>{
  const result=spawnSync('/bin/bash',['scripts/test_release_source.sh','--phase','ffi','--plan'],{
    env:{ ...process.env,PATH:'/usr/bin:/bin'},encoding:'utf8',
  });
  assert.equal(result.status,0);
  assert.match(result.stdout,/^==> assert_ignored_count parity 20/m);
  assert.doesNotMatch(result.stderr,/missing from PATH|command not found/);
  assert.ok(runner.indexOf('exit 127') < runner.indexOf('trap cleanup EXIT'));
});
test('N1606: initial APP visibility and accessibility name only opening the picker; next step still explicit', ()=>{
  assert.match(Paint,/: "Press APP to choose an app\."\)\);/);
  assert.match(App,/Press APP to choose an app\. Then follow the prompts\. Audio is not saved\./);
  assert.match(files['HyphaJapaneseAppReasonEntries.h'] ?? readFileSync('juce_shell/src/HyphaJapaneseAppReasonEntries.h','utf8'),/APPを押してアプリを選択します。/);
  assert.match(Paint,/App selected\. Press the app button to start comparing\./);
});
test('N1606: Studio compact uses two short lines and retains full tooltip and stopped/not-confirmed distinction', ()=>{
  assert.match(Layout,/return "Stopped size unconfirmed\.\\nFor playback, use SOUND\."/);
  assert.match(MeasureJA,/停止中の処理サイズは未確認\\n再生音の測定はSOUNDで/);
  assert.match(Layout,/Mac output buffer verified\. Studio Pro processing size while stopped is unverified/);
  assert.match(MeasureJA,/設定値だけでは処理サイズは確認できません/);
  assert.match(files['measure/AutoInventoryPainter.cpp'],/description\/tooltip/);
});
test('N1607: actual links and ordinary selection → input → match → audible → END; no new Mac claim', ()=>{
  const jp=readFileSync('docs/manual/reference.ja.md','utf8');
  assert.match(EN,/\[日本語のAPP操作手順\]\(reference\.ja\.md\)/);
  for (const [,f] of jp.matchAll(/\]\(([^)#]+)(?:#[^)]*)?\)/g)) assert.ok(existsSync(join('docs/manual',f)),f);
  const order=['名前は選択を示すだけ','受音を確認','有効な測定区間が揃うと音量が合います','実際に聴こえる','比較を終了（DAWに戻る）'];
  let previous=-1;
  for (const item of order){const i=jp.indexOf(item);assert.ok(i>previous,item); previous=i;}
  assert.match(jp,/選ぶ窓で取り消すと、それまでの比較と音量合わせが続きます（Macは比較が動いている間、Windowsは音量合わせの完了後）/);
  assert.match(jp,/アプリを聴いている間に音が途切れると、新しい音が届くまで無音になり、届いたところから再生が続きます/);
  const host=readFileSync('docs/manual/host_feature_index.md','utf8');
  assert.match(host,/not a compatibility certificate for this version/);
});
