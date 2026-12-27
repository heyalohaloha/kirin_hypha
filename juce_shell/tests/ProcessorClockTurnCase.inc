// Included by verifyPairRelativeClock(): a callback that pushed and returned.
    const auto turn = [] (StoppedPairWindow& w, bool closing, const NativeBlockFacts& f, Word worker) {
        const auto edge = w.push (closing, f, worker);
        w.leave (closing, edge.turn);
        return edge;
    };
    const auto take = [] (ProductRenderClock& c, bool post, const NativeBlockFacts& f) {
        const bool accepted = c.accept (post, f);
        c.leave (post);
        return accepted;
    };
