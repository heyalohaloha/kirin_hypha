// 停止中の測定の見張り：読みが書き込みに重なっても止めない事と、止まった訳が残る事。
// 見張りの時計をこの試験が進める（止められた thread の時間で結果が変わらないように）。
#define KIRIN_HYPHA_TEST_WALL_CLOCK 1
#include "signal/LeakWitness.cpp"
#include <iostream>
#include <memory>
#include <thread>
using namespace hypha::signal_product;
using O = WitnessObservation;
namespace why = hypha::signal_product::witness_why;

#include "WitnessClockRace.inc"

int main()
{
    unsigned bad = 0, checks = 0;
    const auto ck = [&] (bool ok, int line) { ++checks; if (! ok) { ++bad; std::cout << "fail line " << line << "\n"; } };
#define CK(x) ck ((x), __LINE__)
    static constexpr Word base = 1000000000000ULL, serial = 7;
    const auto block = [] (std::int64_t index)
    {
        NativeBlockFacts f {};
        f.prepare = 1; f.tick = base + Word (index) * 20000000; f.render = 96000 + index * 1024; f.position = 4800;
        f.rate = 48000; f.frames = 1024; f.channels = 2; f.precision = 32; f.wrapper = 1; f.source = 2;
        f.transport = f.recording = f.positionValid = 1;
        return f;
    };

    // 理由：止まった後の 1 行に書く値。どれも判定は「quiet でない」のまま。
    const auto broken = [&] (auto change, O input, Word expected, auto values)
    {
        auto bank = std::make_unique<WitnessBank>();
        const auto cell = bank->install (serial, 2, true);
        WitnessBank::Group group; group.observed.push_back ({ cell, serial });
        bank->observe ({ cell, serial }, block (0), O::quiet);
        bank->observe ({ cell, serial }, block (1), O::quiet);
        CK (bank->pin (group));
        CK (! bank->diagnose (group, block (1).tick));
        auto f = block (2); change (f);
        bank->observe ({ cell, serial }, f, input);
        CK (bank->current (group, f.tick) != O::quiet);
        const auto d = bank->diagnose (group, f.tick);
        CK (d.has_value());
        if (! d) return;
        CK ((d->bits & expected) == expected);
        CK (d->route == 2 && d->post && std::string_view (d->peer) == "observed");
        values (*d);
    };
    const auto none = [] (const WitnessDiagnosis&) {};
    broken ([] (auto&) {}, O::heard, why::heard, none);
    broken ([] (auto& f) { f.tick += 200000000; f.render += 9600; }, O::quiet, why::gap | why::render | why::interval,
            [&] (const WitnessDiagnosis& d) { CK (d.gapMs == 220 && d.renderDelta == 9600); });
    broken ([] (auto& f) { f.position += 512; }, O::quiet, why::position,
            [&] (const WitnessDiagnosis& d) { CK (d.positionDelta == 512); });
    broken ([] (auto& f) { f.busy = true; }, O::quiet, why::busy | why::stale, none);
    broken ([] (auto& f) { f.bypass = true; }, O::quiet, why::bypass, none);
    broken ([] (auto& f) { f.transport = 0; }, O::quiet, why::transport, none);
    broken ([] (auto& f) { f.prepare = 2; }, O::quiet, why::prepare, none);
    broken ([] (auto& f) { f.channels = 1; }, O::quiet, why::shape, none);

    // 呼び出しが来なくなった時は、止まってからの ms が残る。
    {
        auto bank = std::make_unique<WitnessBank>();
        const auto cell = bank->install (serial, 1, false);
        WitnessBank::Group group; group.observed.push_back ({ cell, serial });
        bank->observe ({ cell, serial }, block (0), O::quiet);
        bank->observe ({ cell, serial }, block (1), O::quiet);
        CK (bank->pin (group));
        const auto d = bank->diagnose (group, block (1).tick + 155000000);
        CK (d && (d->bits & why::stale) && d->staleMs == 155 && ! d->post);
    }

    // 書き込みと読みを重ねる。静かな区間が続く限り、1 回も「読めない」にしない。
    {
        auto witness = std::make_unique<LeakWitness>();
        CK (witness->bind (serial));
        auto f = block (0);
        witness->observe (serial, f, O::quiet);
        const auto pinned = witness->epoch (serial);
        CK (pinned != 0);
        std::atomic<bool> stop {};
        std::thread writer ([&]
        {
            auto w = block (0);
            for (std::int64_t i = 1; i < 40000000 && ! stop.load(); ++i)
            {
                w.tick = base + Word (i); w.render = 96000 + i * 1024;
                witness->observe (serial, w, O::quiet);
                for (volatile int pause = 0; pause < 200; pause = pause + 1) {} // the callback's idle time
            }
        });
        unsigned refused = 0, lost = 0;
        for (int i = 0; i < 2000000; ++i)
        {
            if (witness->current (serial, base + 50000000) != O::quiet) ++refused;
            if (witness->epoch (serial) != pinned) ++lost;
        }
        stop.store (true);
        writer.join();
        std::cout << "overlap: refused=" << refused << " lost=" << lost << "\n";
        CK (refused == 0 && lost == 0);
    }
    CK (witnessClockRace (3000000));
    CK (callbackClockRace (3000000));
    {
        auto& clock = hypha::live_compare::testCallbackNanos;
        clock.store (base);
        std::atomic<Word> ticks[2] {};
        CK (! callbacksFresh (ticks, base)); // no callback yet
        ticks[0].store (base); CK (! callbacksFresh (ticks, base)); // only one side
        ticks[1].store (base); CK (callbacksFresh (ticks, base));
        CK (callbacksFresh (ticks, base + 99999999) && ! callbacksFresh (ticks, base + 100000000)); // a real gap
        ticks[1].store (base + 10); clock.store (base + 20);
        CK (callbacksFresh (ticks, base + 5)); // ended after the reader took its clock
        clock.store (base + 9); CK (! callbacksFresh (ticks, base + 5)); // ahead of the clock itself
        ticks[0].store (base - 200000000); ticks[1].store (base + 10); clock.store (base + 20);
        CK (! callbacksFresh (ticks, base + 5)); // one side moving does not hide the other's gap
    }

    // 書く側が本当に区間を切った時は、次の 1 回の読みで捕まる。
    {
        const auto live = [&] (auto change, O input, bool heard)
        {
            auto bank = std::make_unique<WitnessBank>();
            const auto cell = bank->install (serial);
            WitnessBank::Group group; group.master = true; group.observed.push_back ({ cell, serial });
            auto f = block (0);
            auto& clock = hypha::live_compare::testCallbackNanos;
            const auto write = [&] (O in)
            { f.tick = clock.fetch_add (3000000) + 3000000; bank->observe ({ cell, serial }, f, in); f.render += f.frames; };
            write (O::quiet); write (O::quiet);
            CK (bank->pin (group));
            const auto from = Word (f.render) - 1;
            write (O::quiet);
            const auto before = clock.load();
            CK (bank->current (group, before) == O::quiet);
            change (f);
            write (input);
            // The reader's clock may be older than the block that broke the interval.
            const auto wanted = heard ? O::heard : O::invalid;
            CK (bank->current (group, before) == wanted);
            CK (bank->observation (group, from, from + 1, before) == wanted);
        };
        live ([] (auto& f) { f.render += 9600; }, O::quiet, false);
        live ([] (auto& f) { f.position += 512; }, O::quiet, false);
        live ([] (auto&) { hypha::live_compare::testCallbackNanos.fetch_add (120000000); }, O::quiet, false);
        live ([] (auto&) {}, O::heard, true);
        // A tick ahead of the clock itself is still refused.
        auto witness = std::make_unique<LeakWitness>();
        CK (witness->bind (serial));
        auto f = block (0);
        f.tick = hypha::live_compare::testCallbackNanos.load() + 3600000000000ULL;
        witness->observe (serial, f, O::quiet);
        CK (witness->current (serial, hypha::live_compare::callbackWallNanos()) == O::invalid);
    }
    std::cout << "witness diagnosis: " << checks << " checks, " << bad << " failed\n";
    return bad ? 1 : 0;
}
