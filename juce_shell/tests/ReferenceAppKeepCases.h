#pragma once
#include "../src/HyphaReferenceAppEntry.h"
#include "../src/HyphaReferenceAppKeep.h"
#include "AppRailTypographyContract.h"

namespace hypha::tests
{
// APP の入口と REFERENCE の面の分け方。補助の有無に依らず、APP の状態を直接渡して見る。
inline void verifyAppButtonsStayInPlace()
{
    using Snapshot = app_compare::PostAppSnapshot;
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        for (const int width : { 900, 1420, 600, 300 })
        {
            const juce::Rectangle<int> body (0, 0, width, 500);
            Snapshot waiting; waiting.phase = Snapshot::Phase::idle; waiting.twoMix = true;
            auto matching = waiting; matching.phase = Snapshot::Phase::matching;
            matching.generation = 7; matching.selectedPid = 42; matching.matchPercent = 35;
            matching.hostLive = matching.dawSignal = matching.appSignal = true;
            std::array<juce::Rectangle<int>, 3> first {};
            const auto check = [&] (const Snapshot& snapshot, bool keep, bool access, bool returnControl)
            {
                reference_ui::AppEntry entry;
                entry.layoutIn (body, snapshot, keep, access, returnControl);
                int side = 0;
                for (const auto* id : { "reference-app-daw", "reference-app-app", "reference-app-options" })
                {
                    const auto* button = entry.findChildWithID (id);
                    KIRIN_REQUIRE (button != nullptr);
                    const auto place = button->getBounds() + entry.getPosition();
                    auto& expected = first[static_cast<std::size_t> (side++)];
                    if (expected.isEmpty()) expected = place;
                    KIRIN_REQUIRE (place == expected);
                }
                KIRIN_REQUIRE (reference_ui::AppButtonTypographyAudit::namesCentred (entry));
                // アプリを選択前の APP の釦には、二行目の一言を出さない。
                KIRIN_REQUIRE (! reference_ui::AppButtonTypographyAudit::drawsSecondLine (entry));
            };
            check (waiting, true, false, false);   // 帯（REFERENCE が上に出る）
            check (waiting, false, false, false);  // 待ちで全面
            check (matching, false, false, false); // 進行中で全面
            check (matching, true, false, true);   // 進行中で帯
            check (waiting, false, true, false);   // 案内の面
            // A footer can trim the available body. Then compare the actual
            // rail in a translated reference panel, not a local button rect.
            const auto shifted = body.translated (41, 17);
            const int footer = shifted.getBottom() - 58;
            std::array<juce::Rectangle<int>, 3> clipped {};
            for (const bool busy : { false, true })
                for (const bool guide : { false, true })
                {
                    reference_ui::AppEntry entry;
                    entry.layoutIn (shifted, busy ? matching : waiting, ! guide, guide, false, footer);
                    int index = 0;
                    for (const auto* id : { "reference-app-daw", "reference-app-app", "reference-app-options" })
                    {
                        const auto* button = entry.findChildWithID (id);
                        KIRIN_REQUIRE (button != nullptr);
                        const auto place = button->getBounds() + entry.getPosition();
                        auto& expected = clipped[static_cast<std::size_t> (index++)];
                        if (expected.isEmpty()) expected = place;
                        KIRIN_REQUIRE (! place.isEmpty() && place == expected && shifted.contains (place)
                            && place.getBottom() < footer);
                    }
                }
        }
    }
}

inline void verifyAppWaitKeepsUsableReference()
{
    verifyAppButtonsStayInPlace();
    using Snapshot = app_compare::PostAppSnapshot;
    const juce::Rectangle<int> body (0, 0, 900, 500);
    Snapshot app; app.phase = Snapshot::Phase::idle; app.twoMix = true;
    reference_ui::AppEntry entry;
    reference_ui::State owner; owner.targetsEnabled = true; // Kirin OS の利用権あり・library は未着
    const auto waiting = entry.layoutIn (body, app, reference_ui::keepsReferenceBesideApp (owner), false, false);
    KIRIN_REQUIRE (entry.isVisible() && waiting.getHeight() > body.getHeight() / 2
        && entry.getY() >= waiting.getBottom()); // 上に REFERENCE、下に APP の帯
    app.phase = Snapshot::Phase::matching;
    KIRIN_REQUIRE (entry.layoutIn (body, app, reference_ui::keepsReferenceBesideApp (owner), false, false).isEmpty()
        && entry.getBounds() == body); // APP が進行中は APP が全部の面
    app.phase = Snapshot::Phase::idle;
    const reference_ui::State unowned;
    KIRIN_REQUIRE (! reference_ui::keepsReferenceBesideApp (unowned));
    const auto guide = entry.layoutIn (body, app, false, true, false);
    KIRIN_REQUIRE (! guide.isEmpty() && entry.getY() >= guide.getBottom()); // 案内の面は残り、下に APP の帯
}
}
