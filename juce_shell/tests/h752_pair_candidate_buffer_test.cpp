// Standalone native test; compile on the supervisor's permitted verification Mac.
// No JUCE dependency. The product header (not a duplicate implementation) is exercised.
#include "../src/HyphaPairCandidateBuffer.h"
#include <cstddef>
#include <vector>
#include <iostream>
struct Row { std::size_t id{}; };
int main()
{
    for (const std::size_t n : {1u, 31u, 32u, 33u, 40u, 100u, 511u, 512u, 600u})
    {
        bool complete = false;
        std::vector<std::size_t> attempts;
        const auto rows = hypha::pair_candidates::readPairRows<Row>(
            [&] (Row* dest, std::size_t cap) {
                attempts.push_back(cap);
                const auto count = std::min(n,cap);
                for (std::size_t i=0;i<count;++i) dest[i].id=i;
                return count;
            }, &complete);
        if (rows.size()!=std::min(n,std::size_t{512}) || complete!=(n<512)) return 1;
        for (std::size_t i=0;i<rows.size();++i) if (rows[i].id!=i) return 2;
        for (std::size_t i=0;i<attempts.size();++i)
            if(attempts[i]!=(std::size_t{32}<<i)) return 3;
        if (attempts.back()>512) return 4;
        std::cout << n << ' ' << rows.size() << ' ' << complete << '\n';
    }
    for (const std::size_t n : {1u, 33u, 40u, 100u, 512u, 600u})
    {
        std::size_t calls=0; bool complete=false;
        const auto rows=hypha::pair_candidates::readPairRows<Row>(
            [&] (Row*, std::size_t cap) { ++calls; return std::min(n,cap); },
            &complete, hypha::pair_candidates::maximumCapacity);
        if (calls!=1 || rows.size()!=std::min(n,std::size_t{512}) || complete!=(n<512)) return 5;
    }
}
