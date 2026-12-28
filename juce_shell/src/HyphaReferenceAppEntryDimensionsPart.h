    static constexpr int bottomGap = 8;
    struct Dimensions { int width, height, more, gap, pad; };
    static Dimensions controls (int width) noexcept
    {
        if (width >= 740) return {326, 66, 66, 10, 16};
        if (width >= 500) return {256, 50, 52, 8, 8};
        if (width >= 390) return {182, 40, 46, 6, 4};
        if (width >= 335) return {155, 38, 38, 5, 3};
        return {124, 32, 34, 4, 2};
    }
    bool listening() const noexcept
    {
        return app_compare::presentsAudibleApp (state);
    }
    // While the App is chosen the DAW comes back only with this button, also when the App has gone silent.
    bool offersDaw() const noexcept
    {
        return matching() || state.rematchQueued || state.rematchMeasuring
            || (state.matchPercent == 100 && state.generation != 0 && (state.hearingApp || state.appChosen));
    }
