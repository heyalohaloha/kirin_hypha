#include "../../src/app_compare/AppRouteRecoveryCopy.h"
#include <cassert>
#include <iostream>
using namespace hypha::app_compare;
int main(){
 using R=PostHelperLifecycle::Reason;
 for(auto x:{R::closed,R::hostRateChanged,R::outputDeviceChanged,R::windowsOutputInvalidated,R::helperExited,R::deadline,R::owner,R::permission}){
  assert(requiresFreshMatchAfterRouteLoss(x));assert(routeRecoveryMatchKey(x,false));assert(!routeRecoveryMatchKey(x,true));
 }
 for(auto x:{R::none,R::returned,R::stopped,R::captureUnavailable,R::level,R::noSignal,R::protectedAudio})
 {assert(!requiresFreshMatchAfterRouteLoss(x));assert(!routeRecoveryMatchKey(x,false));}
 std::cout<<"8 route loss / 7 other conditions; pending return never offers restart\n";
}
