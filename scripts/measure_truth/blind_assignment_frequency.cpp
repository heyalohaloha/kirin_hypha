// Aggregate-only benign fairness check of the existing OS random assignment path.
#include "../../juce_shell/src/reference_audition/ReferenceBlindSession.cpp"
#include <iostream>
#include <cmath>
#include <array>
int main(){using namespace hypha::reference_audition;constexpr int samples=100000;int count=0,run=0,longest=0;bool previous=false;std::array<int,4> pairs{};
 for(int i=0;i<samples;++i){const bool bit=secureRandomBit();count+=bit;if(i&&bit==previous)++run;else run=1;longest=std::max(longest,run);if(i)++pairs[(previous?2:0)+(bit?1:0)];previous=bit;}
 double expected=(samples-1)/4.0,chi=0;for(int n:pairs)chi+=(n-expected)*(n-expected)/expected;
 // Broad predeclared sanity bars; one frequency sample is not certification of random independence.
 bool ok=std::abs(count-samples/2)<=800&&chi<20&&longest<35;
 std::cout<<"draws\t"<<samples<<"\nones\t"<<count<<"\nzeros\t"<<samples-count<<"\npair00\t"<<pairs[0]<<"\npair01\t"<<pairs[1]<<"\npair10\t"<<pairs[2]<<"\npair11\t"<<pairs[3]<<"\nchi_square\t"<<chi<<"\nlongest_run\t"<<longest<<"\n"<<(ok?"PASS":"FAIL")<<'\n';return ok?0:1;}
