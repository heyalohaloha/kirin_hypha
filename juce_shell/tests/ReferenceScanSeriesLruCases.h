void verifySeriesLru()
{
    const auto series = [] {
        auto result = std::make_shared<metric::SeriesData>();
        result->frames.resize (4); result->fullScanComplete = true;
        return result;
    };
    metric::SeriesCache cache;
    for (int i = 0; i < 8; ++i) require (cache.insert (juce::String (i), series()), "eight full series admitted");
    require (cache.size() == 8 && cache.bytes() <= metric::SeriesCache::maximumBytes, "song and byte bounds");
    require (cache.find ("0") != nullptr, "touch oldest makes it most recently used");
    require (cache.insert ("8", series()) && !cache.find ("1") && cache.find ("0") && cache.find ("8"),
             "ninth song evicts least recently used, not oldest inserted");
    metric::SeriesCache probe;
    require (probe.insert ("a", series()), "measure accounted series storage");
    const auto one = probe.bytes();
    metric::SeriesCache small (one * 2);
    require (small.insert ("a", series()) && small.insert ("b", series()) && small.size() == 2, "exact byte limit fits");
    require (small.find ("a") && small.insert ("c", series()) && !small.find ("b") && small.find ("a")
        && small.size() == 2 && small.bytes() == one * 2, "byte bound evicts LRU before eight songs");
    auto oversized = series(); oversized->frames.resize (100);
    require (!small.insert ("large", oversized) && small.size() == 2 && small.bytes() == one * 2,
             "oversized series rejected without evicting or truncating cached facts");
    auto prefix = series(); prefix->fullScanComplete = false;
    require (!small.insert ("prefix", prefix), "partial Cue is never a full-series cache entry");
    require (small.insert ("a", series()) && small.size() == 2 && small.bytes() == one * 2,
             "replacement does not double-count storage");
}
