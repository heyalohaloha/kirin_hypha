    // INV-LC7 / LC10: the content offset, measured every two seconds of proven playback.
    struct LiveCompareOffsetWatch
    {
        std::uint32_t run = 0;
        double nextAt = 0.0, warningUntil = 0.0, rate = 0.0;
        std::int64_t lag = 0;
        hypha::live_compare::OffsetMonitor monitor;
    };
    LiveCompareOffsetWatch liveCompareOffset;
    // INV-LC16: AUTO and the point the last explicit MATCH approved (PRE gain, true-peak ceiling).
    struct LiveCompareAuto
    {
        bool on = false, hiddenStopNoticePending = false;
        double approvedPreDb = 0.0, ceilingDbtp = 0.0, nextAt = 0.0;
        bool matchKnown = false;  // approvedPreDb and ceilingDbtp hold this LISTEN's MATCH
        hypha::live_compare::FollowLimit limit = hypha::live_compare::FollowLimit::none;
        double shortDb = 0.0, peakDbtp = -std::numeric_limits<double>::infinity();
    };
    LiveCompareAuto liveCompareAuto;
