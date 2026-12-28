// Included with MenuRange in the operations menu.
    template <size_t N>
    constexpr bool disjointMenuRanges (const MenuRange (&ranges)[N])
    {
        for (size_t i = 0; i < N; ++i)
            if (ranges[i].first <= 0 || ranges[i].last < ranges[i].first
                || (i && ranges[i - 1].last >= ranges[i].first)) return false;
        return true;
    }
