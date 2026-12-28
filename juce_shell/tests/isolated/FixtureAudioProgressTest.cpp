#include "../FixtureAudioProgress.h"
#include <array>
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

int main()
{
    using namespace std::chrono_literals;
    using Time = std::chrono::steady_clock;
    std::array<std::thread,4> jobs;
    std::atomic<int> passed {};
    const auto until = [&] { return Time::now()+2s; };
    for (auto& job : jobs) job = std::thread ([&] {
        hypha::tests::FixtureAudioProgress gate;
        std::atomic<unsigned> state {};
        auto advanced = [&] (unsigned value) { state.store (value); gate.changed(); };
        advanced (1);
        if (! gate.waitUntil (until(), [&] { return state.load()==1; })) return;
        bool workerOk = true;
        std::thread audioFixture ([&] {
            advanced (2);
            workerOk = gate.waitUntil (until(), [&] { return state.load()==3; });
            if (workerOk) advanced (4);
        });
        const bool pause = gate.waitUntil (until(), [&] { return state.load()==2; });
        advanced (3);
        const bool resumed = gate.waitUntil (until(), [&] { return state.load()==4; });
        audioFixture.join();
        const bool absent = ! gate.waitUntil (Time::now()+1ms, [&] { return state.load()==5; });
        if (pause && resumed && workerOk && absent) ++passed;
    });
    for (auto& job : jobs) job.join();
    std::cout<<passed.load()<<"/4 independent fixture workers notified; missing event still misses deadline.\n";
    return passed.load() == 4 ? 0 : 1;
}
