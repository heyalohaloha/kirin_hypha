import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync, writeFileSync, rmSync} from 'node:fs';import {readSplitSource as readFileSync} from './h830/read_split_source.mjs';
import { execFileSync } from 'node:child_process';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
const src = file => readFileSync('juce_shell/src/'+file,'utf8');
const app=src('HyphaReferenceAppEntry.h'), paint=src('HyphaReferenceAppEntryPaint.h');
const match=src('HyphaReferenceAppMatchingText.h'), view=src('app_compare/AppMatchPresentation.h');
const measure=src('measure/MeasurePlanControlsLayout.h'), layout=src('measure/MeasureLayout.h');
const ja=src('HyphaJapaneseReferenceAbcv.cpp')+src('HyphaJapaneseReference.cpp')+src('HyphaJapaneseObservatory.cpp')+src('HyphaJapaneseMeasureStops.cpp');
const functionBody=(text,name,next)=>{
  const i=text.indexOf(name), j=text.indexOf(next,i+name.length);
  assert.ok(i>=0 && j>i,name);
  return text.slice(i,j).trim();
};

test('JA and EN strings for ordinary status and the SIGNAL next action exist',()=>{
  for(const pair of [
    ['Waiting for DAW output','DAW の出力を確認中'],
    ['Ending comparison.','比較を終了しています。'],
    ['Start DAW playback.','DAW を再生します'],
    ['Check DAW playback and output','DAWの再生と出力を確認します'],
    ['Waiting for measurement','測定待ち'],
    ['Output while matching: DAW','音量合わせ中の出力は DAW'],
    ['Select the measurement plan again','測定計画を再選択します'],
  ]) assert.ok(ja.includes('{ "'+pair[0]+'", u8"'+pair[1]+'" }'),pair.join(' / '));
  assert.ok(layout.includes('PRE と DAW を確認しています。'));
  assert.ok(layout.includes('Wait while Hypha checks PRE and DAW.'));
  assert.ok(!layout.includes('Wait until the button is enabled.'));
});

test('APP: same primary return copy reaches paint and APP/DAW AX title/tooltip/description',()=>{
  assert.match(paint,/message \(tr \(key\)\);/);
  assert.match(paint,/app_compare::returnPhaseDisplayKey \(state\)/);
  assert.match(app,/returnCopy = ordinaryReturnCopy\(\)/);
  assert.match(app,/appDetail = returnCopy != nullptr \? i18n::tr \(returnCopy\) : explanation\(\)/);
  assert.match(app,/app\.setTooltip \(appDetail\);[\s\S]*?app\.setTitle \(i18n::tr \("APP: %1"\)\.replace \("%1", anew != nullptr \? i18n::tr \(anew\) : appDetail\)\);/);
  assert.match(app,/dawDetail = returnCopy != nullptr \? i18n::tr \(returnCopy\)/);
  assert.match(app,/auto appDescription = appDetail;/);
  assert.match(app,/returnCopy == nullptr && matchStatus == app_compare::MatchDisplay::current/);
  assert.match(match,/state\.replacementFailure == Reason::none \? app_compare::returnPhaseDisplayKey/);
});

test('APP: both-inputs measurement wait is heard once and not conflated with level progress',()=>{
  assert.match(paint,/firstPairWaitingDisplayKey \(state\)\) level = tr \(waiting\)/);
  assert.match(app,/firstPairWaitingDisplayKey \(state\)\)\s*return i18n::tr \(waiting\) \+ " \/ " \+ i18n::tr \("Output while matching: DAW"\)/);
  assert.equal((app.match(/firstPairWaitingDisplayKey \(state\)/g)||[]).length,1);
});

test('MEASURE: confirmation uses existing readiness; descriptions and tooltip reset every refresh',()=>{
  assert.match(measure,/! automatic && ! actionablePlan \? planBlock\s*: measure_face::MeasureLayout::confirmationHelp \(ready, japanese, asking\)/);
  assert.match(measure,/runAuto.setTitle \(askBuffer \|\| ready \? runAuto.getButtonText\(\) : disabledStartReason\)/);
  assert.match(measure,/repeatPlan.setTitle \(askBuffer \|\| \(ready && actionablePlan\) \? repeatPlan.getButtonText\(\) : disabledPlanReason\)/);
  assert.match(measure,/unavailable::set \(repeatPlan, ready && actionablePlan, disabledPlanReason\)/);
  assert.match(measure,/const auto planHelp = askBuffer \? bufferHelp : ! \(ready && actionablePlan\) \? disabledPlanReason\s*: confirm && ! automatic \? guidance : juce::String\(\);\s*repeatPlan.setDescription \(planHelp\);\s*repeatPlan.setTooltip \(planHelp\);/);
  assert.match(measure,/unavailable::set \(runAuto, ready, disabledStartReason\)/);
});

test('SIGNAL selector: normal action and its independent unavailable reason share the tooltip and AX descriptor',()=>{
  assert.match(measure,/const bool canChoosePlan = actionable && \(! hasSelectedPlan\(\) \|\| ! selectedSignal\(\).locked\)/);
  assert.match(measure,/Selecting a plan does not start it\."\) : cannotChoosePlan/);
  assert.match(measure,/changePlan.setDescription \(planHelp\);\s*changePlan.setTooltip \(planHelp\);\s*unavailable::set \(changePlan, canChoosePlan, cannotChoosePlan\)/);
  assert.match(measure,/This SIGNAL plan only reads a saved result. Choose a measurement plan to start/);
});

test('the display-only return and first-pair functions discriminate 14 ordinary snapshots',()=>{
  const code = functionBody(view,'constexpr const char* activeReturnDisplayKey','// An ordinary closing phase')
    +'\n'+functionBody(view,'constexpr const char* returnPhaseDisplayKey','// Ordinary display only')
    +'\n'+functionBody(view,'constexpr const char* firstPairWaitingDisplayKey','inline const char* matchDisplayHint');
  const spoken = functionBody(match,'const char* ordinaryReturnCopy()','public:');
  const boilerplate = `
    #include <cstring>
    #include <iostream>
    namespace app_compare {
    enum class DawPlaybackView { unknown, stopped, playing };
    struct PostAppSnapshot {
      enum class Phase { idle, ready, matching, listening, recovering, unavailable };
      enum class Reason { none, stopped, returned, other };
      Phase phase=Phase::idle;
      Reason reason=Reason::none,replacementFailure=Reason::none;
      bool hostLive=false,localDawOutputPending=false,awaitingAOutput=false,twoMix=true;
      bool dawSignal=false,appSignal=false,matchPaused=false,dawRejected=false;
      unsigned generation=0,selectedPid=0,pendingReturnEpoch=0,matchPercent=0,dawTicks=0,appTicks=0;
    };
    bool showsAppReturnPending(const PostAppSnapshot& s) { return s.awaitingAOutput || s.localDawOutputPending || s.pendingReturnEpoch; }
    ${code}
    }
    using S=app_compare::PostAppSnapshot;
    using P=S::Phase;
    using Reason=S::Reason;
    struct Fixture { S state; app_compare::DawPlaybackView dawPlayback=app_compare::DawPlaybackView::unknown; ${spoken} };
    bool eq(const char* a,const char* b){return a && b && std::strcmp(a,b)==0;}
    int main(){
      Fixture f;
      int ok=0;
      auto check = [&] (bool v) { ok+=v; };
      f.state.localDawOutputPending=true; f.state.hostLive=true;
      check(eq(f.ordinaryReturnCopy(),"Waiting for DAW output"));
      f.state.hostLive=false;
      check(eq(f.ordinaryReturnCopy(),"Check DAW playback and output"));
      f.dawPlayback=app_compare::DawPlaybackView::playing;
      check(eq(f.ordinaryReturnCopy(),"Waiting for DAW output"));
      f.dawPlayback=app_compare::DawPlaybackView::stopped;
      check(eq(f.ordinaryReturnCopy(),"Start DAW playback."));
      f.state.hostLive=true;
      check(eq(f.ordinaryReturnCopy(),"Start DAW playback."));
      f.state.hostLive=false; f.dawPlayback=app_compare::DawPlaybackView::unknown;
      f.state.localDawOutputPending=false; f.state.pendingReturnEpoch=7; f.state.phase=P::matching;
      check(eq(f.ordinaryReturnCopy(),"Check DAW playback and output"));
      f.state.reason=Reason::other;
      check(f.ordinaryReturnCopy()==nullptr);
      f.state={}; f.state.phase=P::recovering;
      check(eq(f.ordinaryReturnCopy(),"Ending comparison."));
      f.state.awaitingAOutput=true;
      check(eq(f.ordinaryReturnCopy(),"Waiting for DAW output"));
      f.state.replacementFailure=Reason::other;
      check(f.ordinaryReturnCopy()==nullptr);
      f.state={}; f.state.phase=P::matching; f.state.hostLive=true; f.state.generation=3;
      f.state.selectedPid=12; f.state.dawSignal=f.state.appSignal=true;
      check(eq(app_compare::firstPairWaitingDisplayKey(f.state),"Waiting for measurement"));
      f.state.dawRejected=true; // too quiet to count: the DAW is asked for, not a longer wait
      check(app_compare::firstPairWaitingDisplayKey(f.state)==nullptr);
      f.state.dawRejected=false; f.state.dawTicks=1;
      check(app_compare::firstPairWaitingDisplayKey(f.state)==nullptr);
      f.state.dawTicks=0; f.state.localDawOutputPending=true;
      check(app_compare::firstPairWaitingDisplayKey(f.state)==nullptr);
      std::cout << ok << "/14";
      return ok!=14;
    }
  `;
  const dir=mkdtempSync(join(tmpdir(),'hn-n1606-a11y.'));
  try{
    const cpp=join(dir,'proof.cpp'), bin=join(dir,'proof');
    writeFileSync(cpp,boilerplate);
    execFileSync('/usr/bin/nice',['-n','15','/usr/bin/clang++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',cpp,'-o',bin]);
    assert.equal(execFileSync(bin,{encoding:'utf8'}),'14/14');
  } finally { rmSync(dir,{recursive:true,force:true}); }
});
