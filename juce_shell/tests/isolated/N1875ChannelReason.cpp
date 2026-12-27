#include "../../src/signal/ProductTemporalReasons.h"
#include "../../src/measure/MeasuredChannel.h"
#include <cassert>
#include <cstring>
int main(){
  using namespace hypha::signal_product;
  using namespace hypha::measure_face;
  for(int n=0;n<=9;++n)for(int mask=0;mask<=3;++mask)assert(std::strcmp(unreadChannelReason(n,mask),"NOT MEASURED")==0);
  assert(std::strcmp(unreadChannelReason(10,0),"NOT MEASURED")==0);
  assert(std::strcmp(unreadChannelReason(10,1),"No signal on L")==0);
  assert(std::strcmp(unreadChannelReason(10,2),"No signal on R")==0);
  assert(std::strcmp(unreadChannelReason(10,3),"No signal")==0);
  assert(std::strcmp(unreadChannelReason(10,4),"NOT MEASURED")==0);
  assert(std::strcmp(measuredChannel(11,1),"MONO")==0);
  assert(std::strcmp(measuredChannel(11,2),"L")==0);
  assert(std::strcmp(measuredChannel(16,2),"L+R")==0);
  assert(std::strcmp(measuredChannel(14,2),"L/R max")==0);
  assert(std::strcmp(measuredChannel(44,2),"")==0);
}
