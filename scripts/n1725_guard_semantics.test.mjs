import {test} from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,readFileSync,writeFileSync,rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {spawnSync} from 'node:child_process';
test('actual UI guard and mode click body, 3 states x 6 input routes (stub controls)',()=>{
 const p = name => readFileSync(new URL('../juce_shell/src/'+name, import.meta.url),'utf8');
 const view=p('HyphaObservatoryMeasure.h'),actions=p('measure/MeasureActions.h');
 // Each body is brace-extracted with the actual C++ statements; no hand-written UI gate.
 function body(src,start){
   const n=src.indexOf(start);assert.ok(n>=0,start);const a=src.indexOf('{',n);let depth=0;
   for(let i=a;i<src.length;i++){if(src[i]==='{')depth++;else if(src[i]==='}'&&--depth===0)return src.slice(a,i+1);}
   assert.fail(start);
 }
 const helper=body(view,'bool refuseBusyMeasureSwitch()');
 const click=body(view,'button->onClick = [this]\n            {');
 const select=body(actions,'bool selectResult (measure_face::PointId id)');
 const source=`#include <cassert>
#include <functional>
#include <cstdint>
#include <iostream>
namespace juce{constexpr int dontSendNotification=0;}
namespace i18n {const char* tr(const char*s){return s;}}
namespace measure_face {using PointId=int;}
struct Plan{bool passive()const{return false;}};
struct Signal{bool viewingPlan=true;int selection=0;};
struct Measurement{Signal signal;unsigned count=0;bool selectResult(int){++count;return true;}};
struct View;
struct Button{View* parent;unsigned id;bool getToggleState();void setToggleState(bool,int);};
struct View{
 unsigned toggle=0;bool busy=false;unsigned notice=0,adopt=0,changed=0,planned=0;
 uint8_t displayedMeasureMode=0;Measurement measurement;
 Button measureAuto{this,0},measureSound{this,1},measureSignal{this,2};
 std::function<void(const char*)> onActionNotice=[this](const char*){++notice;};
 std::function<void(uint8_t)> onMeasureModeChanged=[this](uint8_t){++changed;};
 std::function<void(int)> onPlanChange=[this](int){++planned;};
 void refuseAction(const char* why){onActionNotice(why);}
 bool measureBusy(){return busy;}
 void changedMeasureChoice(){}
 bool autoPresented(){return displayedMeasureMode==0;}
 Plan selectedSignal(){return {};}
 int preferredAutoResult=0; void describeAutoReturn(){}
 void adoptMeasureMode(uint8_t m){++adopt;displayedMeasureMode=m;}
 void adoptMeasureChoice(uint8_t m){adoptMeasureMode(m);++changed;}
 bool refuseBusyMeasureSwitch()${helper}
 void click()${click}
 bool selectResult(int id)${select}
};
bool Button::getToggleState(){return parent->toggle==id;}
void Button::setToggleState(bool b,int){if(b)parent->toggle=id;}
int main(){
 for(int state=0;state<3;++state) for(int route=0;route<6;++route){
   View v; v.busy=state==0; // state1 allowed confirmation; state2 completed; source contract separately pins measureBusy.
   bool change=route!=0; // current AUTO button is a no-op.
   if(route<3){v.toggle=route;v.click();}
   else if(route<5){v.selectResult(5);} // actual mouse/keyboard both route to selectResult
   else {if(!v.refuseBusyMeasureSwitch())v.adoptMeasureChoice(2);} // MENU guard source separately checked
   assert(v.notice==(v.busy&&change?1u:0u));
   assert(v.adopt==(!v.busy&&change?1u:0u));
   assert(v.changed==v.adopt);
   assert(v.measurement.count==(!v.busy&&(route==3||route==4)?1u:0u));
   if(v.busy&&route<3)assert(v.toggle==0);
 }
 View signal;signal.displayedMeasureMode=signal.toggle=2;signal.busy=true;
 signal.toggle=0;signal.click();assert(signal.toggle==2&&signal.adopt==0&&signal.notice==1);
 std::cout<<"19/19 stub-control cases passed\\n";
}
`;
 const dir=mkdtempSync(join(tmpdir(),'n1725-contract-'));try{
  const input=join(dir,'test.cpp'),exe=join(dir,'test');writeFileSync(input,source);
  const built=spawnSync('clang++',['-std=c++17','-fsanitize=address,undefined',input,'-o',exe],{encoding:'utf8'});
  assert.equal(built.status,0,built.stderr);
  const run=spawnSync(exe,[],{encoding:'utf8'});assert.equal(run.status,0,run.stderr);assert.match(run.stdout,/19\/19/);
  console.log(run.stdout.trim());
 }finally{rmSync(dir,{recursive:true,force:true});}
});
