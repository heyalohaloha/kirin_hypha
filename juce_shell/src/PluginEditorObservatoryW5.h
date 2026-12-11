#pragma once

inline void refreshObservatoryW5 (hypha::observatory::View& view, KirinHyphaProcessorBase& processor,
                                 const KirinObservatoryFrame& frame, bool frameUsable, bool watchBase)
{
    KirinW5LevelDelta w5 {};
    const bool w5Ready = frameUsable && !watchBase && view.w5LevelVisible()
        && processor.pollW5LevelDelta (frame, w5);
    view.setW5Level (frame, w5Ready ? &w5 : nullptr);
}

// Watch へ渡す TIME の組と LEVEL の詳細を、表示の状態から決めて処理側へ置く
// （PluginEditorObservatory.cpp の行数を 500 行以下に保つため、呼び出しの組み立てをここへ分けた）。
inline void stageObservatoryWatchTimePair (hypha::observatory::View& view, KirinHyphaProcessorBase& processor,
                                           std::uint64_t window, bool blocked, hypha::observatory::Domain domain,
                                           const KirinObservatoryFrame& frame, bool frameUsable, bool watchBase)
{
    processor.stageWatchTimePair (window, ! blocked
        && view.target() == hypha::observatory::ObservationTarget::delta
        && (domain == hypha::observatory::Domain::time || domain == hypha::observatory::Domain::level),
        frameUsable && ! watchBase && view.w5LevelVisible() ? &frame : nullptr);
}

inline void stageObservatoryWatchMeterDetail (hypha::observatory::View& view, KirinHyphaProcessorBase& processor,
                                              std::uint64_t window, const KirinObservatoryFrame& frame, bool frameUsable)
{
    processor.stageWatchMeterDetail (window, frameUsable ? &frame.meter : nullptr,
        view.vuCalibration(), view.compactMaximum(), view.sessionSummaryPending());
}
