// TimeSnapshotContractTest.cpp の中だけで読み込む（packet・history・hasText を使う）。
void verifyPartialReading (i18n::Language language)
{
  // LIVE packet with a missing value: the shown dash must have a reason, even when the independent
  // PSR is also waiting. S alone names its 3-second window; a missing True Peak stays neutral.
  for (const bool peakToo : { false, true })
  {
    auto partial = packet();
    partial.main.current.finite_mask &= ~(1u << static_cast<unsigned> (Metric::shortTerm));
    if (peakToo) partial.main.current.finite_mask &= ~(1u << static_cast<unsigned> (Metric::truePeak));
    partial.psr.current.state = KIRIN_TIME_CURRENT_WAITING;
    partial.psr.current.finite_mask = 0;
    partial.psr.reason = KIRIN_TIME_REASON_WAITING;
    const std::unique_ptr<observatory::View> partialHeap (new observatory::View(observatory::Role::post));
    auto& partialView = *partialHeap;
    partialView.setSize (450, 300);
    partialView.setDomain (observatory::Domain::time);
    applyDisplayFacts (partialView, partial);
    require (partialView.setTimeSnapshot (partial, history (480'000), history (470'400), 1'000, 1'000, true),
             "partial main and waiting PSR are accepted independently");
    juce::Image image (juce::Image::ARGB, 450, 300, true);
    juce::Graphics graphics (image);
    text_style::ShownTextLog log;
    partialView.paintEntireComponent (graphics, true);
    const auto expected = juce::String::fromUTF8 (language == i18n::Language::english
        ? peakToo ? "Reading unavailable" : "LUFS-S shows after 3 s of play"
        : peakToo ? u8"測定値は確認できません" : u8"LUFS-S は3秒の再生で表示");
    require (hasText (log, expected) || hasText (log, "POST: " + expected),
             "main missing reading has a visible localized reason even in a shared status line");
  }
}

// 止まっていて 1 度も値が無い面は「履歴を保持」と言わず、次にする事だけを中央に出す。
void verifyStoppedWithoutHistory (i18n::Language language)
{
    const bool ja = language == i18n::Language::japanese;
    for (const bool delta : { false, true })
    {
        auto data = packet();
        for (auto* component : { &data.main, &data.psr })
        {
            component->current.state = KIRIN_TIME_CURRENT_STOPPED;
            component->current.finite_mask = 0;
            component->history_count = 0;
        }
        if (delta)
        {
            const auto cutoff = data.psr.current.cutoff;
            data.main = data.psr;
            data.main.current.cutoff = cutoff;
        }
        const std::unique_ptr<observatory::View> heap (new observatory::View(observatory::Role::post));
        auto& view = *heap;
        view.setSize (600, 400);
        view.setDomain (observatory::Domain::time);
        applyDisplayFacts (view, data);
        require (view.setTimeSnapshot (data, {}, {}, 1'000, 1'000, true), "a stopped view with no reading is accepted");
        juce::Image image (juce::Image::ARGB, 600, 400, true);
        juce::Graphics graphics (image);
        text_style::ShownTextLog log;
        view.paintEntireComponent (graphics, true);
        const auto next = juce::String::fromUTF8 (delta
            ? (ja ? u8"PRE と接続中に再生すると、ここに差が出ます。" : "Play with a PRE paired. The difference appears here.")
            : (ja ? u8"DAW を再生すると、ここに音の変化が出ます。" : "Play your DAW and the passage of time appears here."));
        require (hasText (log, next), "an empty stopped TIME says the next step in the middle");
        require (! hasText (log, juce::String::fromUTF8 (ja ? u8"停止中（履歴を保持）" : "Stopped; history held")),
                 "an empty stopped TIME never claims to hold a history");
    }
}
