import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const repo=new URL('../../',import.meta.url);
const read=n=>readFileSync(new URL(n,repo),'utf8');
const code=read('juce_shell/src/HyphaLiveBlindPreference.cpp');
const fixture=read('juce_shell/tests/BlindPreferenceRevealContract.h')+read('juce_shell/tests/BlindPreferenceComponentTest.h');
const blind=read('juce_shell/src/live_compare/LiveBlindSession.h');
const processor=read('juce_shell/src/PluginProcessorBlindPreference.cpp');
const entry=read('juce_shell/src/HyphaBlindScreen.cpp');
function state({planned=5,votes=0,viewActive=true,played=0,coherent=true,relisten=false,answeredEpoch=6,epoch=6,lost=false,already=false,authority=true}={}){
 const canReveal=votes>0 && !already;
 const credit=viewActive && !lost && !already && played===3 && coherent && !relisten;
 return {canReveal,credit,ui:canReveal&&credit,delivery:canReveal&&credit&&authority,
   mapping:canReveal&&credit&&authority&&answeredEpoch===epoch,final:votes===planned};
}
test('first answer and exact current-position credit are separate predicates in shipping and fixture',()=>{
 assert.match(code,/screen\.revealEnabled = memory->preference\.canReveal\(\) && current\.trial\.hasCurrentRevealCredit\(\)/);
 assert.match(blind,/return active && !invalidated && !revealed && played == 3 && creditCoherent && !needsRelisten;/);
 assert.match(blind,/preferenceAnswers == 0\s*\|\| !round\.hasCurrentRevealCredit\(\)/);
 assert.match(processor,/revealLiveBlindPreference[\s\S]*?! currentBlindReceipt \(liveCompare\)\) return false;/);
 assert.deepEqual(state({played:3}),{canReveal:false,credit:true,ui:false,delivery:false,mapping:false,final:false});
 assert.equal(state({votes:1,played:3,viewActive:false}).ui,false);
 assert.match(fixture,/status\.trial\.active = true/);
});
test('an approved answer in the last epoch neither grants a new one, nor becomes extra votes',()=>{
 assert.match(fixture,/trial\.epoch; status\.trial\.played = 0/);
 assert.match(fixture,/a historical answer does not authorise REVEAL for an unheard new assignment/);
 for(const played of [0,1,2])
   assert.equal(state({votes:1,played,epoch:7}).ui,false);
 assert.equal(state({votes:1,played:3,epoch:7,relisten:true}).ui,false);
 assert.equal(state({votes:1,played:3,epoch:7,coherent:false}).ui,false);
});
test('legitimate early REVEAL remains through ordinary action before final vote; unanswered mapping remains absent',()=>{
 assert.equal(state({votes:1,played:3}).mapping,true);
 const partial=state({votes:1,played:3,epoch:7});
 assert.equal(partial.ui,true); assert.equal(partial.mapping,false); assert.equal(partial.final,false);
 assert.match(fixture,/early REVEAL can use the still-current answered assignment while next is pending/);
 assert.match(fixture,/early REVEAL works after both current sides without requiring a second vote/);
 assert.match(fixture,/view\.requestReveal\(\) && status\.trial\.revealed/);
 assert.match(entry,/! shown\.revealShown \|\| ! shown\.revealEnabled \|\| ! onReveal/);
 assert.match(code,/const bool mayMap = currentRoundAnswered\(\);/);
});
test('backend refusal is separate from editor callback delivery; final positive still exists',()=>{
 let final=state({votes:5,played:3,answeredEpoch:10,epoch:10});
 assert.equal(final.final,true); assert.equal(final.mapping,true);
 final=state({votes:5,played:3,answeredEpoch:10,epoch:10,authority:false});
 assert.equal(final.ui,true); assert.equal(final.delivery,false);
 assert.match(fixture,/a stale UI request does not override processor rejection/);
 assert.match(fixture,/the final current-epoch request opens RESULT/);
});
test('the copy rule clears only the stale generic invitation, independent of enabling and legacy mode',()=>{
 const legacy=code.indexOf('if (singleListen) return;');
 const rule=code.indexOf('screen.revealEnabled = ',legacy);
 const copy=code.indexOf('suppressUnavailableAction',rule);
 const final=code.indexOf('if (screen.votingComplete)',copy);
 assert.ok(legacy!==-1 && legacy<rule && rule<copy && copy<final);
 assert.match(code,/if \(deck == "Reveal the sources when ready"\) deck\.clear\(\)/);
 assert.match(code,/screen\.revealEnabled && !screen\.guidanceShown\)\s*screen\.instruction = "All rounds answered; reveal when ready"/);
 assert.match(fixture,/named result has an answer in its actual revealed assignment/);
 assert.match(fixture,/early partial image uses the ordinary current-epoch REVEAL/);
});

test('the native case is wired and both owned test files remain under 500 lines',()=>{
 const body=read('juce_shell/tests/BlindPreferenceComponentTest.h');
 const helper=read('juce_shell/tests/BlindPreferenceRevealContract.h');
 assert.match(body,/#include "BlindPreferenceRevealContract.h"/);
 assert.match(body,/verifyRevealGate \(require, file\);/);
 assert.ok(body.split('\n').length-1<=500 && helper.split('\n').length-1<=500);
});
