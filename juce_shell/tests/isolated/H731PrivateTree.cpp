#include "../../src/app_compare/WinPrivateTreeProof.h"
#include <map>
#include <vector>
#include <cassert>
#include <iostream>
using namespace hypha::app_compare::win_tree;
struct I{std::uint32_t pid;std::uint64_t birth;};struct L{std::uint32_t pid,parent;};
int main(){
 I root{10,100},child{11,120},leaf{12,130},rival{20,110},other{21,140};
 std::map<unsigned,std::uint64_t> births{{10,100},{11,120},{12,130},{20,110},{21,140},{2,20},{3,40},{40,50}};
 auto read=[&](unsigned p){auto x=births.find(p);return x==births.end()?0:x->second;};
 std::vector<L> links{{11,10},{12,11},{21,20},{20,40},{10,40}};
 assert(belongs(root,root,links,read,2));
 assert(belongs(root,leaf,links,read,2));
 assert(!belongs(root,other,links,read,2));
 auto dup=links;dup.push_back({12,20});assert(!belongs(root,leaf,dup,read,2));
 dup=links;dup.push_back({12,11});assert(!belongs(root,leaf,dup,read,2));
 auto none=links;none.erase(none.begin());assert(!belongs(root,leaf,none,read,2));
 auto host=links;host[1].parent=2;assert(!belongs(root,leaf,host,read,2));
 auto cycle=links;cycle[0].parent=12;assert(!belongs(root,leaf,cycle,read,2));
 auto missing=links;missing[1].parent=99;assert(!belongs(root,leaf,missing,read,2));
 births[12]++;assert(!belongs(root,leaf,links,read,2));births[12]--;
 births[11]=200;assert(!belongs(root,leaf,links,read,2));births[11]=120;
 births[10]++;assert(!belongs(root,leaf,links,read,2));births[10]--;
 unsigned reads=0;auto race=[&](unsigned p)->std::uint64_t{if(p==12&&++reads>=2)return 131;return read(p);};
 assert(!provenParent(leaf,links,race,2));
 // A restarted leaf is admitted only from a fresh identity and still verified chain.
 births[12]=150;assert(!belongs(root,leaf,links,read,2));assert(belongs(root,I{12,150},links,read,2));
 // Shell ancestry and sibling/common ancestor cannot represent selected app.
 assert(!provenParent(root,links,read,2,40));
 assert(!belongs(root,rival,links,read,2));assert(!belongs(root,I{40,50},links,read,2));
 std::cout<<"18 exact tree/duplicate/race/restart/sibling cases passed; no process access or capture\n";
}
