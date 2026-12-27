#pragma once

// Included in hypha::tests / MeasurePanelCheck.h (HN N1687; kept here for the line limit).
template<class Inventory, class Snapshot>
void verifyInventoryReadingAccessibility (observatory::View& view, Inventory& inventory, Snapshot& a, i18n::Language lang)
{
    using ::require;
    const auto noValue = lang == i18n::Language::japanese
        ? juce::String::fromUTF8 (u8"測定値なし") : juce::String ("No measured value");
    auto* invalidAx = inventory.getAccessibilityHandler();
    KIRIN_REQUIRE (invalidAx && invalidAx->getValueInterface());
    KIRIN_REQUIRE (invalidAx->getValueInterface()->getCurrentValueAsString() == noValue);
    KIRIN_REQUIRE (invalidAx->getDescription().contains (noValue));
    // The view keeps its six rows in one order, whatever order a snapshot has them in: the
    // summaries below belong to DYNAMICS, so that is the row to stand on.
    const auto dynamics = [&]
    {
        int index = 0;
        while (juce::String (measure_face::MeasureLayout::inventoryTitle (index)) != "DYNAMICS") KIRIN_REQUIRE (++index < 6);
        return index;
    }();
    auto* next = dynamic_cast<juce::Button*> (view.findChildWithID ("measure-results-next"));
    KIRIN_REQUIRE (next);
    // One row a page here, and the one button goes round: from LOUDNESS (5) to DYNAMICS and back.
    const auto turn = [&] (int from, int to)
    {
        const int pages = (int) a.rows.size();
        for (int left = (to - from + pages) % pages; left > 0; --left) next->onClick();
    };
    turn (5, dynamics);
    const auto savedRow = a.rows[std::size_t (dynamics)];
    const auto show = [&] (measure_face::InventoryEntry row)
    {
        a.rows[std::size_t (dynamics)] = std::move (row);
        ++a.revision;
        view.setAutoSnapshot (a);
        invalidAx = inventory.getAccessibilityHandler();
        KIRIN_REQUIRE (invalidAx && invalidAx->getValueInterface());
        KIRIN_REQUIRE (invalidAx->getTitle().contains (lang == i18n::Language::japanese
            ? juce::String::fromUTF8 (u8"ダイナミクス") : juce::String ("DYNAMICS")));
    };
    show ({ "DYNAMICS", "-40.00 ... -35.00 dBFS RMS", "UNSETTLED", {}, {} });
    KIRIN_REQUIRE (invalidAx->getValueInterface()->getCurrentValueAsString() == noValue);
    KIRIN_REQUIRE (! invalidAx->getDescription().contains ("dBFS RMS"));
    show ({ "DYNAMICS", "0.00 dB", "HISTORY", {}, {} });
    KIRIN_REQUIRE (invalidAx->getValueInterface()->getCurrentValueAsString().contains ("0.00 dB"));
    KIRIN_REQUIRE (! inventory.keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
    show (savedRow);
    turn (dynamics, 5);
}

template<class Result>
void verifyPhaseDeltaHeader (observatory::View& view, const Result& result)
{
    using ::require;
    {
        // Ordinary PHASE result: only a difference on the drawn axis gets a Δ header.
        auto ranged = result;
        auto& probe = ranged.results.front();
        probe.bins = {
            { 19., 0.1, 0.2, 0.1, {}, {}, true, {} },
            { 24000., 0.1, 0.2, 0.1, {}, {}, true, {} }
        };
        probe.focus = 0;
        const auto hasDeltaHeader = [&] {
            view.setSignalSnapshot (ranged);
            text_style::ShownTextLog shown;
            KIRIN_REQUIRE (view.createComponentSnapshot (view.getLocalBounds()).isValid());
            for (const auto& text : shown.texts())
                if (text.startsWith (juce::String::fromUTF8 (u8"Δ"))
                    && text.contains (juce::String::fromUTF8 (u8"°")) && ! text.contains ("POST"))
                    return true;
            return false;
        };
        ++probe.revision;
        KIRIN_REQUIRE (! hasDeltaHeader());
        ++probe.revision;
        probe.bins[0].x = 20.;
        probe.bins[0].post = probe.bins[0].pre;
        probe.bins[0].delta = 0.; // A measured zero on the axis still has a Δ.
        KIRIN_REQUIRE (hasDeltaHeader());
    }
}
