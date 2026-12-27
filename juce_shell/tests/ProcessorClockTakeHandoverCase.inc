// Included by verifyPairRelativeClock(). REAPER on macOS, 2026-12-23: the DAW window
// needed 114 and 139 ms to hand one take to the next, and the whole AUTO list ended.
{
    auto following = run;
    ++following.pair.run; ++following.pair.take;
    const auto warmed = [&] {
        auto clock = std::make_unique<ProductRenderClock> (run);
        for (Word n = 0; n < 54; ++n)
            for (bool post : { false, true })
                require (take (*clock, post, block (n, post)), "warm the pair window");
        return clock;
    };
    for (const Word pause : { Word { 0 }, Word { 13 }, Word { 300 }, Word { 990 } })
    {
        const auto before = warmed();
        ProductRenderClock joined (following, before->stoppedWindow());
        for (Word n = 0; n < 3; ++n)
            for (bool post : { false, true })
                require (take (joined, post, block (54 + pause + n, post)) && joined.observe (post, host, facts)
                         && facts.position == static_cast<std::int64_t> ((54 + n) * 480),
                         "a slow hand-over keeps the pair coordinate");
        require (! take (joined, false, block (54 + pause + 3 + 10, false)),
                 "inside the take a 100 ms gap is still terminal");
    }
    {
        const auto before = warmed();
        ProductRenderClock joined (following, before->stoppedWindow());
        require (! take (joined, false, block (54 + 1000, false)), "a hand-over has its own limit");
    }
    {
        const auto before = warmed();
        ProductRenderClock joined (following, before->stoppedWindow());
        auto f = block (54 + 13, false);
        ++f.position;
        require (! take (joined, false, f), "a seek during the hand-over is terminal");
    }
    {
        // The lease completes between PRE and POST of one block.
        const auto before = warmed();
        ProductRenderClock joined (following, before->stoppedWindow());
        require (take (joined, true, block (54, true)) && joined.gathering (true)
                 && ! joined.observe (true, host, facts), "half a turn supplies nothing");
        for (bool post : { false, true })
            require (take (joined, post, block (55, post)) && joined.observe (post, host, facts)
                     && facts.position == 54 * 480, "the next whole turn opens the take");
    }
    for (const Word pause : { Word { 0 }, Word { 1 }, Word { 13 } })
    {
        // The registry retires the last take between PRE and POST of one block, so POST never
        // closes it (REAPER, 2026-12-23 04:51: the next take ended on its first block).
        const auto before = warmed();
        require (take (*before, false, block (54, false)), "the last take's PRE opens a silent block");
        ProductRenderClock joined (following, before->stoppedWindow());
        for (Word n = 0; n < 3; ++n)
            for (bool post : { false, true })
                require (take (joined, post, block (55 + pause + n, post)) && joined.observe (post, host, facts)
                         && facts.position == static_cast<std::int64_t> ((54 + n) * 480),
                         "a block nobody closed is not counted");
        require (take (joined, false, block (58 + pause, false)) && ! take (joined, false, block (59 + pause, false)),
                 "inside the take a missing POST is still terminal");
    }
    {
        // The same, and the new lease completes before that block's own POST.
        const auto before = warmed();
        require (take (*before, false, block (54, false)), "the last take's PRE opens a silent block");
        ProductRenderClock joined (following, before->stoppedWindow());
        require (take (joined, true, block (54, true)) && joined.gathering (true), "half a turn supplies nothing");
        for (bool post : { false, true })
            require (take (joined, post, block (55, post)) && joined.observe (post, host, facts)
                     && facts.position == 54 * 480, "the next whole turn opens the take");
    }
}
