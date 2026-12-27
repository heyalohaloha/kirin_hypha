#include "../src/HyphaMissingPairRepairChoice.h"
#include <cassert>
#include <string>
#include <vector>
using hypha::pair_repair::uniqueMissingRepairIndex;
struct C { std::string instanceId; bool available; };
int main(){
 auto test=[](const std::vector<C>& rows,std::size_t claims=0){return uniqueMissingRepairIndex(rows,std::string("old"),claims,[](const C& c){return c.available&&!c.instanceId.empty();});};
 assert(test({{"new",true}})==0);
 assert(test({{"other",false},{"new",true}})==1);
 assert(!test({{"old",true},{"new",true}}));
 assert(!test({{"old",false},{"new",true}}));
 assert(!test({{"new",true},{"rival",true}}));
 assert(!test({{"new",false}}));
 assert(!test({{"",true}}));
 assert(!test({}));
 assert(!test({{"new",true}},32));
 std::vector<C> truncated(32,{"other",false});truncated[0]={"new",true};assert(!test(truncated));
 assert(!test({{"new",true},{"new",false}}));
 assert(!test({{"new",true},{"",false}}));
 assert(!test({{"new",true},{"rival",false},{"rival",false}}));
 assert(!uniqueMissingRepairIndex(std::vector<C>{{"new",true}},std::string{},0,[](auto){return true;}));
 std::vector<C> almost;for(int i=0;i<30;++i) almost.push_back({"other"+std::to_string(i),false});
 almost.push_back({"new",true});assert(test(almost)==30);
}
