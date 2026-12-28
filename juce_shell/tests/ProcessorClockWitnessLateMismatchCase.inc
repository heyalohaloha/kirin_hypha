    // A prior valid series is not permission to close a block whose PRE has not
    // returned. Stable playhead and timestamp are not independent proof of order.
    StoppedPairWindow laterMismatch (run);
    for (Word n = 0; n < 54; ++n)
    {
        const auto w = 17 + (n % 2);
        require (turn (laterMismatch, false, block (n, false), w).state != State::unknown
                 && turn (laterMismatch, true, block (n, true), w).state != State::unknown,
                 "completed windows may hand off to another worker");
    }
    require (laterMismatch.push (false, block (54, false), 17).state == State::relative
             && laterMismatch.push (true, block (54, true), 18).state == State::unknown
             && laterMismatch.push (false, block (55, false), 17).state == State::unknown,
             "POST inside an unreturned PRE is not exact evidence, including after readiness");
    // Read-ahead on both sides of every turn is one kind of processing; a mixed turn is not.
    {
        StoppedPairWindow ahead (run);
        const auto as = [&] (Word n, bool post, std::uint8_t kind)
        { auto f = block (n, post); f.processing = kind; return turn (ahead, post, f, 17).state; };
        for (Word n = 0; n < 54; ++n)
            require (as (n, false, 3) != State::unknown && as (n, true, 3) != State::unknown,
                     "a read-ahead pair closes the stopped interval");
        require (as (54, false, 3) == State::relative && as (54, true, 2) == State::unknown
                 && as (55, false, 2) == State::unknown, "one pair turn is one kind of processing");
    }
