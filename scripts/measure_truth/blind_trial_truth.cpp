#include "../../juce_shell/src/HyphaBlindPreferenceTrial.h"
#include <iostream>
#include <cmath>
#include <array>
namespace bp=hypha::blind_preference;
int main(){int pass=0,fail=0;auto row=[&](std::string name,unsigned a,unsigned b,unsigned planned,unsigned gotA,unsigned gotB,bool expected,bool actual){bool ok=expected==actual&&a==gotA&&b==gotB;(ok?pass:fail)++;std::cout<<name<<'\t'<<a<<'\t'<<b<<'\t'<<planned<<'\t'<<gotA<<'\t'<<gotB<<'\t'<<expected<<'\t'<<actual<<'\t'<<(ok?"PASS":"FAIL")<<'\n';};
 for(int trial=0;trial<60;++trial){int planned=trial%2?10:5,answerCount=(trial/2)%(planned+1);bp::Trial t;bool ok=t.begin(planned,7,1);unsigned a=0,b=0;
  for(int j=0;j<answerCount;++j){bool chosenA=((trial*17+j*7)%11)<5;int anonymous=((trial+j)%3)==0?2:1;
   ok &= t.observePlayed(7,j+1,1)&&!t.canAnswer()&&!t.answer(anonymous,chosenA);
   ok &= !t.observePlayed(8,j+1,3)&&!t.canAnswer()&&t.observePlayed(7,j+1,3)&&t.answer(anonymous,chosenA);
   ok &= !t.answer(anonymous,chosenA);a+=chosenA;b+=!chosenA;
   if(j+1<answerCount)ok &= t.armNext(7,j+2);}
  auto pre=t.summary();ok &= pre.a==a&&pre.b==b;
  bool reveal=t.reveal();ok &= reveal==(answerCount>0);
  auto s=t.summary();row("counts/"+std::to_string(trial),a,b,planned,s.a,s.b,true,ok);
  // The probability statement is only supported for all independently planned rounds.
  row("probability-eligibility/"+std::to_string(trial),a,b,planned,s.a,s.b,answerCount==planned,s.chance.available);
  if(answerCount>0)row("ratio/"+std::to_string(trial),a,b,planned,s.a,s.b,true,s.total()==unsigned(answerCount)&&s.tied()==(a==b));
  t.reset();row("reset/"+std::to_string(trial),0,0,planned,t.summary().a,t.summary().b,true,t.summary().total()==0&&!t.canReveal());
 }
 for(unsigned n=2;n<=10;++n)for(unsigned a=0;a<=n;++a){unsigned expected=0,k=std::max(a,n-a);for(unsigned code=0;code<(1u<<n);++code){unsigned ones=0;for(unsigned j=0;j<n;++j)ones+=(code>>j)&1u;expected+=ones>=k||n-ones>=k;}
 auto p=bp::probability(a,n-a);row("binomial/"+std::to_string(n)+"/"+std::to_string(a),expected,1u<<n,n,p.numerator,p.denominator,true,p.available);}
 for(int n:{2,3,4,5}){bp::Trial t;t.begin(10,99,1);for(int i=0;i<n;++i){t.observePlayed(99,i+1,3);t.answer(1,true);if(i+1<n)t.armNext(99,i+2);}t.randomnessFailed();bool ok=t.reveal();auto s=t.summary();row("failed-draw/"+std::to_string(n),n,0,10,s.a,s.b,true,ok&&!s.chance.available);}
 std::cerr<<"pass="<<pass<<" fail="<<fail<<'\n';return fail?1:0;}
