#pragma once
// N910 (v33z124): included inside TimeSnapshotContractTest.cpp after its helpers (packet, history,
// applyDisplayFacts, require); kept apart because that file is at its line budget.

void verifyLateTimePacketAfterHostFormatChange()
{
    const std::unique_ptr<observatory::View> viewHeap (new observatory::View (observatory::Role::post));
    auto& view = *viewHeap;
    view.setSize (375, 250);
    view.setDomain (observatory::Domain::time);
    const auto old = packet();
    auto meter = applyDisplayFacts (view, old);
    require (view.setTimeSnapshot (old, history (480'000), history (470'400), 1'000, 1'000, true),
             "adopt a valid TIME publication before the resize/layout boundary");
    ++meter.meter.generation;
    meter.meter.sample_rate = 96'000;
    meter.meter.channels = 1;
    view.setObservatoryFrame (meter, true);
    const auto& accepted = view.acceptedTimePresentation();
    require (accepted.main().history.empty() && accepted.psr().history.empty(),
             "new source retires the absolute and delta lanes");
    require (!view.setTimeSnapshot (old, history (480'000), history (470'400), 1'010, 1'010, true)
             && accepted.main().history.empty() && accepted.psr().history.empty(),
             "a late packet from the old format cannot revive retired history");
    auto next = old;
    next.post_span.generation = meter.meter.generation;
    next.post_span.sample_rate = meter.meter.sample_rate;
    next.post_span.channels = meter.meter.channels;
    next.main.current.span = next.psr.current.span = next.post_span;
    auto main = history (480'000), psr = history (470'400);
    for (auto* rows : { &main, &psr })
        for (auto& item : *rows) item.generation = meter.meter.generation;
    require (view.setTimeSnapshot (next, std::move (main), std::move (psr), 1'020, 1'020, true)
             && accepted.main().history.size() == 2u && accepted.main().currentAvailable (Metric::shortTerm),
             "a genuinely current source can still populate HISTORY");
}

