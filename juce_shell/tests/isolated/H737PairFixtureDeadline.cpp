#include "../AutomaticPairFixtureDeadline.h"
#include <cassert>
#include <chrono>
using namespace std::chrono;
int main(){
 using hypha::test_pair_deadline::expired;
 auto open=steady_clock::time_point{}, release=open+milliseconds(1797);
 assert(!expired(false,open+milliseconds(4999),open,release));
 assert(expired(false,open+milliseconds(5001),open,release));
 assert(!expired(true,open+milliseconds(6496),open,release)); // actual Intel contention 4699 eligible
 assert(!expired(true,open+milliseconds(5284),open,open+milliseconds(1990))); // actual product 3294 eligible
 assert(expired(true,release+milliseconds(5001),open,release));
}
