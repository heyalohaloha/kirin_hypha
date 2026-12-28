#include "SelectedProcessFamily.h"
#include <cassert>
using namespace hypha::app_compare::mac;
static FamilyNode node(int pid,int parent,int birth,unsigned micro=0)
{
 return {{pid,static_cast<std::uint64_t>(birth),micro,static_cast<std::uint32_t>(parent)},{},true,false,false,false};
}
int main(){
 auto root=node(10,1,5);root.independentApplication=true;
 auto direct=node(11,10,6),mid=node(12,10,6),leaf=node(13,12,7);
 auto good=std::vector<FamilyNode>{root,direct,mid,leaf};
 assert(allowedMember(good,root.identity,2,3,13));
 auto bad=good;bad[1].identity.birthMicroseconds=1000000;
 assert(!allowedMember(bad,root.identity,2,3,11));
 bad=good;bad[2].identity.birthMicroseconds=1000000;bad[3].identity.birthSeconds=8;
 assert(!allowedMember(bad,root.identity,2,3,13));
 // Detached leaf with invalid birth must not enter membership.
 auto detached=node(14,1,8,1000000);detached.responsible=root.identity;detached.uniqueResponsibility=true;
 bad=good;bad.push_back(detached);assert(!allowedMember(bad,root.identity,2,3,14));
 assert(familyChange(true,true,{4,5},{4,4})==FamilyChange::retire);
 assert(familyChange(true,true,{4,5},{0,4})==FamilyChange::retire);
 assert(familyChange(true,true,{4,5},{5,4})==FamilyChange::retire);
 assert(familyChange(true,true,{4,5},{4,5})==FamilyChange::retain);
 assert(familyChange(true,true,{4,5},{4,6})==FamilyChange::update);
}
