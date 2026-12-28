// 停止中の組の窓：PRE と POST が別の thread でも、前の側の callback が終わった順なら続け、
// 終わっていない・飛んだ時は切る。
#include "signal/ProductRenderClock.h"
#include <iostream>
#include <thread>
using namespace hypha::signal_product;
using State = StoppedPairWindow::State;
using Why = wait_cause::WindowEdge;

int main()
{
    std::atomic<unsigned> bad {}, checks {};
    const auto ck = [&] (bool ok, int line)
    { ++checks; if (! ok && bad++ < 8) std::cout << "fail line " << line << "\n"; };
#define CK(x) ck ((x), __LINE__)
    PreparedRun run {};
    run.preparation = 31; run.pair.generation = 77; run.pair.clock = 81;
    run.pair.plan = 23; run.pair.run = 37; run.pair.take = 42;
    run.pair.post.post = 1;
    for (auto* endpoint : { &run.pair.pre, &run.pair.post })
    {
        auto& h = endpoint->host;
        h.prepare = endpoint->post ? 19 : 17;
        h.clockEpoch = endpoint->post ? 23 : 29;
        h.clockSource = KIRIN_HYPHA_CLOCK_STOPPED_PAIR;
        h.rate = 48000; h.frames = 480; h.precision = 32; h.channels = 2; h.wrapper = 2;
    }
    const auto block = [] (Word turn, bool post)
    {
        NativeBlockFacts f {};
        f.tick = 1000000000 + turn * 10000000 + (post ? 1000 : 0);
        f.prepare = post ? 19 : 17;
        f.position = 3072; f.positionValid = 1;
        f.rate = 48000; f.frames = 480; f.channels = 2; f.wrapper = 2; f.precision = 32;
        f.transport = 1; f.recording = 1;
        return f;
    };
    const auto turn = [] (StoppedPairWindow& w, bool closing, const NativeBlockFacts& f, Word worker)
    {
        const auto edge = w.push (closing, f, worker);
        w.leave (closing, edge.turn);
        return edge;
    };
    const auto brokenBy = [&] (Why why, int line)
    { ck (wait_cause::windowEdge.exchange (0) == static_cast<std::uint8_t> (why), line); };

    // (a) 60 s of blocks. Which of two threads runs each role changes, so a pair turn is
    // sometimes one worker and sometimes two. The window's own exit marks are the only hand-over
    // between the threads: nothing else orders them.
    {
        constexpr Word blocks = 6000;
        StoppedPairWindow window (run);
        std::atomic<bool> stop {};
        std::atomic<unsigned> crossed {};
        const auto worker = [&] (unsigned me)
        {
            for (Word n = 0; n < blocks && ! stop.load (std::memory_order_relaxed); ++n)
                for (const bool post : { false, true })
                {
                    if (me != ((n / (post ? 3 : 7)) & 1)) continue;
                    // PRE waits for the last POST, POST for this PRE, as a serial chain does.
                    const auto other = post ? (n + 1) * 480 : n * 480;
                    while (other && ! window.finished (! post, other) && ! window.failed())
                        std::this_thread::yield();
                    const auto edge = window.push (post, block (n, post), 17 + me);
                    const bool right = edge.offset == n * 480 && edge.turn == (n + 1) * 480
                        && edge.state == (n < 51 ? State::gathering : State::relative);
                    if (post && (edge.workerEvidence & 3u) == 2) ++crossed;
                    CK (right);
                    if (! right) stop.store (true, std::memory_order_relaxed);
                    window.leave (post, edge.turn);
                }
        };
        std::thread first (worker, 0u), second (worker, 1u);
        first.join(); second.join();
        CK (! window.failed() && ! stop.load());
        CK (crossed.load() > 1000 && crossed.load() < blocks);
        std::cout << "threads: blocks=" << blocks << " crossed=" << crossed.load() << "\n";
    }
    wait_cause::windowEdge.store (0);
    // (b) POST while PRE of the same block has not returned.
    for (const Word postWorker : { Word { 1 }, Word { 2 } })
    {
        StoppedPairWindow w (run);
        CK (w.push (false, block (0, false), 1).state == State::gathering);
        CK (w.push (true, block (0, true), postWorker).state == State::unknown && w.failed());
        brokenBy (Why::unfinished, __LINE__);
    }
    // (c) The next PRE while the last POST has not returned.
    for (const Word preWorker : { Word { 1 }, Word { 2 } })
    {
        StoppedPairWindow w (run);
        CK (turn (w, false, block (0, false), 1).state == State::gathering);
        CK (w.push (true, block (0, true), 1).state == State::gathering);
        CK (w.push (false, block (1, false), preWorker).state == State::unknown && w.failed());
        brokenBy (Why::unfinished, __LINE__);
    }
    // (d) One side skipped once.
    {
        StoppedPairWindow w (run);
        CK (turn (w, false, block (0, false), 1).state == State::gathering);
        CK (turn (w, false, block (1, false), 2).state == State::unknown);
        brokenBy (Why::sequence, __LINE__);
    }
    {
        StoppedPairWindow w (run);
        CK (turn (w, false, block (0, false), 1).state == State::gathering);
        CK (turn (w, true, block (0, true), 2).state == State::gathering);
        CK (turn (w, true, block (1, true), 2).state == State::unknown);
        brokenBy (Why::sequence, __LINE__);
    }
    // A mark of an earlier block never stands for this one.
    {
        StoppedPairWindow w (run);
        CK (turn (w, false, block (0, false), 1).state == State::gathering);
        CK (turn (w, true, block (0, true), 1).state == State::gathering);
        CK (w.push (false, block (1, false), 1).state == State::gathering);
        CK (w.push (true, block (1, true), 2).state == State::unknown);
        brokenBy (Why::unfinished, __LINE__);
    }
    // A hand-over opens again the block the last take left open. The last PRE's mark has
    // the same number; it must not stand for the PRE that is still inside.
    for (const bool returned : { false, true })
    {
        StoppedPairWindow w (run);
        CK (turn (w, false, block (0, false), 1).state == State::gathering);
        const auto again = w.push (false, block (1, false), 1, true);
        CK (again.state == State::gathering && again.turn == 480);
        if (returned) w.leave (false, again.turn);
        State closed {};
        std::thread post ([&] { closed = w.push (true, block (1, true), 2).state; });
        post.join();
        CK (closed == (returned ? State::gathering : State::unknown) && w.failed() != returned);
        if (! returned) brokenBy (Why::unfinished, __LINE__);
    }
    std::cout << "stopped pair threads: " << checks.load() << " checks, " << bad.load() << " failed\n";
    return bad.load() ? 1 : 0;
}
