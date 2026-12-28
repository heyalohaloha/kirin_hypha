#include "../../src/app_compare/PostHelperPrivateSelection.h"
#include <cassert>
#include <iostream>
using namespace hypha::app_compare;
int main(){
 using K=PostHelperSelectionKind;
 const PostHelperHello offer{PostHelperHelloKind::offer,33,100,200};
 PostHelperSelection picked{K::selected,42,23,17,{'Q','A',' ','(','4','2',')'}}, reported{};
 std::array<std::uint8_t,postHelperSelectionBytes> bytes{},second{};
 assert(writePostHelperSelection(bytes.data(),bytes.size(),offer,picked));
 assert(readPostHelperSelection(bytes.data(),bytes.size(),offer,K::selected,reported));
 assert(reported.displayName==picked.displayName);
 auto stale=offer;--stale.epoch;assert(!readPostHelperSelection(bytes.data(),bytes.size(),stale,K::selected,reported));
 assert(!readPostHelperSelection(bytes.data(),48,offer,K::selected,reported));
 second=bytes;second[4]=1;second[5]=0;assert(!readPostHelperSelection(second.data(),second.size(),offer,K::selected,reported));
 auto bad=picked;bad.displayName={};assert(!writePostHelperSelection(second.data(),second.size(),offer,bad));
 bad=picked;bad.displayName[2]='\n';assert(!writePostHelperSelection(second.data(),second.size(),offer,bad));
 bad=picked;bad.displayName.fill('X');assert(!writePostHelperSelection(second.data(),second.size(),offer,bad));
 bad=picked;bad.displayName[100]='X';assert(!writePostHelperSelection(second.data(),second.size(),offer,bad));
 assert(writePostHelperSelection(second.data(),second.size(),offer,{K::shown}));
 assert(readPostHelperSelection(second.data(),second.size(),offer,K::shown,reported));
 assert(!readPostHelperSelection(second.data(),second.size(),offer,K::selected,reported));
 auto shown=PostHelperSelection{K::shown};shown.displayName=picked.displayName;
 assert(!writePostHelperSelection(second.data(),second.size(),offer,shown));
 PostHelperSelectionExchange x(offer);
 assert(x.select(bytes.data(),bytes.size(),reported));
 assert(!x.select(bytes.data(),bytes.size(),reported)); // stale choice does not overwrite current epoch
 assert(writePostHelperSelection(second.data(),second.size(),offer,{K::start}));
 assert(x.start(second.data(),second.size()));
 assert(!x.start(second.data(),second.size()));
 std::cout<<"authenticated display-only label + positive shown + stale/invalid facts rejected\n";
}
