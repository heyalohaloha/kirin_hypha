// Ordinary SIGNAL presentation fixtures, included inside hypha::tests.
inline void verifyStoppedSignalMenuReason()
{
    // Ordinary presentation payloads only: no request callbacks or native menu dispatch.
    const char* reasons[] = { measure_face::unverifiedStoppedCopy,
        "BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY", "BLOCKED CUBASE READING PAIR",
        "BLOCKED VST CALLBACK SIZE CHANGING", "BLOCKED WIN SIGNAL FAMILY",
        "BLOCKED WIN SIGNAL CLOCK", "BLOCKED WIN SIGNAL BUFFER" };
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const auto chosen = i18n::ScopedLanguage (language);
        const auto v = std::make_unique<observatory::View> (observatory::Role::post);
        v->setSize (900, 600);
        v->setDomain (observatory::Domain::measure);
        v->restoreMeasureMode (2u);
        measure_face::SignalSnapshot snapshot;
        auto& plan = snapshot.selection;
        plan.plan = 21; plan.sampleRate = 48000; plan.buffer = 512;
        plan.repeats = 1; plan.family = "LEVEL";
        plan.segments.push_back ({ measure_face::Wave::sine, 1000., 1000., -36., 48000, 1, "L/R" });
        v->setSignalSnapshot (snapshot);
        KIRIN_REQUIRE (v->hasSelectedPlan() && ! v->selectedSignal().passive());
        for (const auto* input : reasons)
        {
            v->setSignalControls (1, false, input);
            const auto text = v->signalStartNotice (true);
            const auto split = i18n::tr (measure_face::MeasureLayout::compactBlockText (input));
            KIRIN_REQUIRE (split.containsChar ('\n') && ! text.containsChar ('\n'));
            KIRIN_REQUIRE (text == split.replace ("\n", " / "));
            KIRIN_REQUIRE (v->signalStartNotice (false) == i18n::tr (measure_face::MeasureLayout::blockText (input)));
            int width = 0, height = 0;
            auto& lf = kirin_popup::appearance();
            lf.getIdealPopupMenuItemSize (text, false, ui_contract::pairMenuItemHeight, width, height);
            KIRIN_REQUIRE (width > 0 && height > 0 && width + 2 * lf.getPopupMenuBorderSize() <= 900);
        }
        v->setSignalControls (1, false, "BLOCKED OTHER MEASUREMENT");
        KIRIN_REQUIRE (v->signalStartNotice (true) == i18n::tr ("Wait for the other measurement to finish"));
    }
}

inline void verifyPassiveSignalPlanReason()
{
    // A display-only view inside the ordinary panel test; never dispatch its native menu.
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const auto chosen = i18n::ScopedLanguage (language);
        for (const auto width : { 300, 900 })
        {
            const auto viewHeap = std::make_unique<observatory::View> (observatory::Role::post);
            auto& view = *viewHeap;
            view.setSize (width, width * 2 / 3);
            view.setDomain (observatory::Domain::measure);
            view.restoreMeasureMode (2u);
            const auto missing = i18n::tr ("Select the measurement plan again");
            KIRIN_REQUIRE (view.signalStartNotice (true) == missing);
            KIRIN_REQUIRE (view.signalStartNotice (false) == missing);
            measure_face::SignalSnapshot savedOnly;
            const auto& family = "CPU";
            auto& selected = savedOnly.selection;
            selected.plan = 21;
            selected.sampleRate = 48000;
            selected.buffer = 512;
            selected.repeats = 1;
            selected.family = family;
            selected.segments.push_back ({ measure_face::Wave::silence, 0., 0., -60., 4800, 2, "L/R" });
            view.setSignalSnapshot (savedOnly);
            KIRIN_REQUIRE (view.hasSelectedPlan() && view.selectedSignal().passive());
            const auto item = view.signalStartNotice (true);
            const auto notice = view.signalStartNotice (false);
            KIRIN_REQUIRE (item == i18n::tr ("Saved result only.\nChoose a measurement plan.").replace ("\n", " / "));
            KIRIN_REQUIRE (! item.containsChar ('\n') && item != missing);
            KIRIN_REQUIRE (notice == i18n::tr ("This SIGNAL plan only reads a saved result. Choose a measurement plan to start."));
            view.setSignalSnapshot ({});
            KIRIN_REQUIRE (view.signalStartNotice (true) == missing);
        }
    }
}
