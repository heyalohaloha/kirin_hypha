// Included inside Observatory View. RUN owns the typed history adoption stamp.
public:
    void setRunSummaryMode (bool);
    void adoptRunHistory (std::uint64_t revision, const std::vector<KirinTimeHistoryEntryV2>&);
    bool runSummaryAvailable() const noexcept { return runSummary.available(); }
    const run_summary::Result& watchRunSummary() const noexcept { return runSummary; }
private:
    void clearRunSummary() { runSummary = {}; runHistoryRevision.reset(); }
    bool showRunSummary = false;
    std::optional<std::uint64_t> runHistoryRevision;
    run_summary::Result runSummary;
public:
