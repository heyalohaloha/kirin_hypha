// KirinHyphaProcessorBase class-scope declarations, editor message thread only.
// Watch へ渡す表示の根拠を、表示側から処理側へ置く口（stage*）と、表示用の観測を読む口（poll*）。
// PluginProcessor.h の行数を 500 行以下に保つため、ここへ分けた（宣言の中身は同じ）。
void stageWatchTimePair (uint64_t window, bool eligible, const KirinObservatoryFrame* level) noexcept;
void stageWatchRunSummary (uint64_t window, const KirinWatchRunSummaryV1*) noexcept;
void stageWatchSharp (uint64_t, const KirinPerceptualView*, const KirinAbsoluteView*, const KirinWatchSharpNeedleV1*, bool, uint64_t authority, uint64_t format, uint32_t absoluteRun = 0, KirinAbsoluteHandoff timing = {}) noexcept;
void stageWatchMeterDetail (uint64_t, const KirinMeterSession*, int, bool, bool) noexcept;
void stageWatchChainAb (uint64_t, const KirinWatchChainAbV1*) noexcept;
void stageWatchPreNeedle (uint64_t, const hypha::metric_needle::Frame*) noexcept;
void stageSpectrumWatchMarks (uint64_t window, const KirinWatchSpectrumMarksV1*, const KirinWatchSpectrumLowPeaksV1*, uint64_t authority, uint64_t format) noexcept;
bool canShareLiveAnalysisWatch() const noexcept;
bool pollObservatoryFrame (KirinObservatoryFrame& out) const;
bool pollW5LevelDelta (const KirinObservatoryFrame&, KirinW5LevelDelta&, int64_t* endpoint = nullptr, uint32_t* pdc = nullptr);
