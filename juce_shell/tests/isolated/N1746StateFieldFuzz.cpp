#include "HyphaRestoreDisconnectFlag.h"
#include "HyphaRestoreDeviceBufferChoice.h"
#include "HyphaObservatoryResizeContract.h"
#include <iostream>
#include <string>
#include <cstdint>
#include <limits>
using namespace hypha;
int main(){
 std::uint32_t seed=0x98234321;
 auto rnd=[&]{seed=seed*1664525u+1013904223u;return seed;};
 unsigned bad=0;
 for(unsigned i=0;i<100000;++i){
  std::string txt;const auto len=rnd()%96;
  for(unsigned j=0;j<len;++j)txt.push_back(static_cast<char>(rnd()>>24));
  if(i%11==0)txt=std::to_string(rnd()%10000);
  if(i%13==0)txt="true";
  if(i%17==0)txt="false";
  const auto flag=state_restore::savedDisconnectFlag(txt);
  const auto b=state_restore::savedBufferChoice(txt);
  const auto p=observatory::savedSizePreset(txt);
  if(flag && txt!="0"&&txt!="1"&&txt!="true"&&txt!="false"){
   // parser also allows case varied English words.
   if(!state_restore::equalsAsciiWord(txt,"true")&&!state_restore::equalsAsciiWord(txt,"false"))++bad;
  }
  if(b>4096||p>=observatory::sizePresets.size())++bad;
  // Old, current, future and malformed numeric state sizes.
  const int version=i%3==0?2:i%3==1?5:2147483647;
  const auto size=observatory::editorSizeFromState(version,p,int(rnd()%100000)-50000,int(rnd()%100000)-50000);
  if(!observatory::validEditorSize(size.width,size.height))++bad;
  auto again=observatory::unpackEditorSize(observatory::packEditorSize(size));
  if(again.width!=size.width||again.height!=size.height)++bad;
 }
 std::cout<<"N1746 state field randomized 100000, "<<bad<<" invalid results\n";return bad!=0;
}
