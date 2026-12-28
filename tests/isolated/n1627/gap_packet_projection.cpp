#include "../../../juce_shell/src/measure/AutoResultHeading.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string_view>
#include <vector>
using namespace std::literals;
namespace demo
{
enum class Outcome { unread, noSubject, interrupted };
struct Evidence {
    std::uint64_t run, origin;
    std::string_view family, explanation;
    bool samePointHasNoTarget; // Requires separately verified, same-run ordinary evidence.
};
constexpr auto reasons = std::array<std::pair<std::string_view, std::string_view>, 7>{{
    {"AttackRelease"sv, "No resolved gain transition"sv},
    {"Burst"sv, "No stable step or burst plateau"sv},
    {"NoiseFloor"sv, "No stationary independent floor"sv},
    {"THD+N"sv, "No stationary silent return"sv},
    {"SMPTE"sv, "No repeatable result above the input floor"sv},
    {"TwinTone"sv, "No repeatable result above the input floor"sv},
    {"Alias"sv, "No repeatable result above the input floor"sv},
}};
Outcome classify(const Evidence& evidence,std::uint64_t current) {
    if (current == 0 || evidence.run != current || evidence.origin == 0 || !evidence.samePointHasNoTarget)
        return Outcome::unread;
    for (const auto& item : reasons)
        if (evidence.family == item.first && evidence.explanation == item.second) return Outcome::noSubject;
    return Outcome::unread;
}
struct Summary {unsigned noSubject, unread; bool interrupted;};
// Pure proof model; not connected to a live snapshot, cannot change files or measurement.
Summary projection(unsigned savedMissing, std::uint64_t run, std::uint64_t explicitInterruptedRun,
                   const std::vector<Evidence>& listed) {
    Summary conservative{0,savedMissing,run != 0 && run == explicitInterruptedRun};
    if (listed.size() > savedMissing || conservative.interrupted) return conservative;
    for (std::size_t i=0;i<listed.size();++i)
        for (std::size_t j=0;j<i;++j)
            if (listed[i].origin == listed[j].origin) return conservative;
    auto out=conservative;
    for (const auto& e : listed)
        if (classify(e,run)== Outcome::noSubject) { ++out.noSubject; --out.unread; }
    return out;
}
}
int main() {
    using namespace demo;
    using namespace hypha::measure_face;
    unsigned checked=0;
    const auto proof=[&](bool success,const char* label){assert(success); ++checked; std::printf("%s\tPASS\n",label);};
    constexpr std::uint64_t run=81;
    std::vector<Evidence> rows;
    unsigned i=0;
    for (auto [family,reason]:reasons) rows.push_back({run,++i,family,reason,true});
    rows.push_back({run,++i,"CPU"sv,"CPU STATE UNKNOWN COUNT"sv,true});
    auto result=projection(8,run,0,rows);
    proof(result.noSubject==7 && result.unread==1 && !result.interrupted,"exact anonymous event: 7 no subject / 1 unread");
    for (auto [family,reason]:reasons)
        proof(classify({run,1,family,reason,false},run)==Outcome::unread,"same saved reason cannot assume no subject in another setup");
    result=projection(8,run,0,{});
    proof(result.noSubject==0&&result.unread==8,"aggregate only preserves the count as unread, never invents seven findings");
    proof(classify({run-1,2,reasons[0].first,reasons[0].second,true},run)==Outcome::unread,"prior-run witness rejected");
    proof(classify({run,0,reasons[0].first,reasons[0].second,true},run)==Outcome::unread,"missing measurement identity rejected");
    proof(classify({run,2,"Other metric"sv,reasons[0].second,true},run)==Outcome::unread,"identical string wrong item is unread");
    proof(classify({run,2,reasons[0].first,"future unknown text"sv,true},run)==Outcome::unread,"unknown reasons are unread");
    proof(classify(rows.back(),run)==Outcome::unread,"CPU observation not absent measurement subject");
    auto dup=rows; dup[2].origin=dup[1].origin;
    proof(projection(8,run,0,dup).unread==8,"duplicate ordinal cannot double count");
    proof(projection(7,run,0,rows).unread==7,"contradictory total cannot replace saved count");
    proof(projection(8,run,run,rows).interrupted,"explicit known same-run interruption independent of totals");
    proof(!projection(8,run,run+1,rows).interrupted,"stale interruption does not change current terminal status");
    proof(autoHeading(true,false,true)==AutoHeading::noResult,"no actual result outranks terminal gaps");
    proof(autoHeading(false,true,true)==AutoHeading::interrupted,"actual interrupted state outranks completed gaps");
    proof(std::string_view(terminalAutoResultTitleKey(false))=="Measurement finished"sv,"full ordinary heading");
    proof(std::string_view(terminalAutoResultTitleKey(true))=="Finished"sv,"short ordinary heading");
    std::printf("projection=%u\n",checked);
    return checked!=22;
}
