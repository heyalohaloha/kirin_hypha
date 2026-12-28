// 読む側が時計を読んだ後に、書く側が新しい区切りを書く。静かな区間が続く間は 1 回も切らない。
// 前の LeakWitness の公開の形だけを使う。時計は 1 回の書きで 1 µs 進める。
inline bool witnessClockRace (unsigned reads)
{
    using namespace hypha::signal_product;
    using O = WitnessObservation;
    constexpr Word serial = 11;
    auto bank = std::make_unique<WitnessBank>();
    const auto cell = bank->install (serial);
    WitnessBank::Group group;
    group.master = true;
    group.observed.push_back ({ cell, serial });
    NativeBlockFacts f {};
    f.prepare = 1; f.render = 96000; f.position = 4800; f.rate = 48000; f.frames = 128;
    f.channels = 2; f.precision = 32; f.wrapper = 1; f.source = 2;
    f.transport = f.recording = f.positionValid = 1;
    auto& clock = hypha::live_compare::testCallbackNanos;
    clock.store (1000000000000ULL);
    const auto write = [&] (O input = O::quiet)
    {
        f.tick = clock.fetch_add (1000) + 1000;
        bank->observe ({ cell, serial }, f, input);
        f.render += f.frames;
    };
    write(); write();
    if (! bank->pin (group)) return false;
    const auto from = static_cast<Word> (f.render) - 1;
    write();
    std::atomic<bool> stop {};
    std::atomic<Word> writes {};
    std::thread writer ([&]
    {
        while (! stop.load (std::memory_order_relaxed))
        {
            write();
            writes.fetch_add (1, std::memory_order_relaxed);
            for (volatile int pause = 0; pause < 2000; pause = pause + 1) {} // the callback's idle time
        }
    });
    while (writes.load() == 0) std::this_thread::yield();
    unsigned refusedCurrent = 0, refusedBoundary = 0;
    const auto began = std::chrono::steady_clock::now();
    const auto first = writes.load();
    for (unsigned i = 0; i < reads; ++i)
    {
        if (bank->current (group, hypha::live_compare::callbackWallNanos()) != O::quiet) ++refusedCurrent;
        if (bank->observation (group, from, from + 1, hypha::live_compare::callbackWallNanos()) != O::quiet)
            ++refusedBoundary;
    }
    const auto seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - began).count();
    const auto written = writes.load() - first;
    stop.store (true);
    writer.join();
    // Seconds of one write during which a read is refused, on average.
    const double window = double (refusedCurrent + refusedBoundary) / (2.0 * reads) / (double (written) / seconds);
    std::cout << "clock race: reads=" << 2 * reads << " writes=" << written << " seconds=" << seconds
              << " refused_current=" << refusedCurrent << " refused_boundary=" << refusedBoundary
              << " window_ns=" << window * 1.0e9 << "\n";
    return refusedCurrent == 0 && refusedBoundary == 0;
}

// PRE と POST の「音の処理が続いている」の判定：読む側の時計より後に終わった区切りは、途切れではない。
inline bool callbackClockRace (unsigned reads)
{
    using hypha::signal_product::callbacksFresh;
    auto& clock = hypha::live_compare::testCallbackNanos;
    clock.store (1000000000000ULL);
    std::atomic<std::uint64_t> ticks[2] {};
    const auto write = [&] { for (auto& tick : ticks) tick.store (clock.fetch_add (1000) + 1000); };
    write();
    std::atomic<bool> stop {};
    std::atomic<std::uint64_t> writes {};
    std::thread writer ([&]
    {
        while (! stop.load (std::memory_order_relaxed))
        { write(); writes.fetch_add (1, std::memory_order_relaxed); }
    });
    while (writes.load() == 0) std::this_thread::yield();
    unsigned refused = 0, ahead = 0;
    for (unsigned i = 0; i < reads; ++i)
    {
        const auto now = hypha::live_compare::callbackWallNanos();
        if (! callbacksFresh (ticks, now)) ++refused;
        if (ticks[1].load() > now) ++ahead; // how often the two overlapped; it depends on the machine's load
    }
    stop.store (true);
    writer.join();
    std::cout << "callback race: reads=" << reads << " ahead=" << ahead << " refused=" << refused << "\n";
    return refused == 0;
}
