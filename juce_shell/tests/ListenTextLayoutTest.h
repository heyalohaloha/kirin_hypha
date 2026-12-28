#pragma once
#include <memory>
#include <iostream>
#include "ListenTextCases.h"
#include "ListenTextPaintChecks.h"
#include "ShownLabelHeight.h"
#include "ListenLayoutShard.h"
#include "../src/AtomicFile.h"
#include "../src/HyphaCaptureHistoryGeometry.h"
namespace hypha::tests
{
inline juce::String withoutWhitespace (juce::String text)
{ return text.removeCharacters (" \t\r\n"); }

template <typename Require>
void verifyAllListenText (Require require, ListenLayoutShard shard = {})
{
    const auto notices = listen_text::notices();
    const auto blindCases = listen_text::blindCases();
    int namedCount = 0, blindCount = 0, clipped = 0;
    juce::StringArray failures;
    juce::String inventory;
    const auto previewDir = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_COMPOSITE_PREVIEW_DIR", {});
    const auto previewTag = shard.count > 1 ? "-s" + juce::String (static_cast<int> (shard.index)) : juce::String();
    std::size_t widthCase = 0;
    const std::unique_ptr<observatory::View> namedHeap (new observatory::View(observatory::Role::post));
    auto& named = *namedHeap; named.setVisible (true);
    live_blind_ui::Component blind;
    for (auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        const auto* blindRestart = "Press END, then start BLIND again.";
        require (i18n::tr (blindRestart) == (language == i18n::Language::japanese
                     ? juce::String::fromUTF8 (u8"ENDの後、BLINDをもう一度開始します。")
                     : juce::String (blindRestart)),
                 "BLIND restart is an explicit instruction, not an automatic restart");
        for (const auto& notice : listen_text::matchSpanNotices)
            require (i18n::tr (notice.english) == (language == i18n::Language::japanese
                         ? juce::String::fromUTF8 (notice.japanese) : juce::String (notice.english)),
                     "MATCH span recovery matches the exact action in each language");
        require (i18n::tr (listen_text::formatChangedStart.english) == (language == i18n::Language::japanese
                     ? juce::String::fromUTF8 (listen_text::formatChangedStart.japanese)
                     : juce::String (listen_text::formatChangedStart.english)),
                 "a format change during the LISTEN press asks for the same press again in each language");
        require (text_style::shownText ("Offline export: wait for POST to return, then press again")
                     == (language == i18n::Language::japanese
                         ? juce::String::fromUTF8 (u8"書き出し中です。POSTの復帰後に押し直します")
                         : juce::String ("Offline export: wait for POST to return, then press again")),
                 "offline return notice has the intended wording in each language");
        if (language == i18n::Language::japanese)
            require (i18n::tr ("Cannot write to folder. Check access.") != "Cannot write to folder. Check access.",
                     "storage failure guidance is translated");
        if (language == i18n::Language::japanese)
            require (i18n::tr ("2MIX has no DRUM; showing TIME / HISTORY") != "2MIX has no DRUM; showing TIME / HISTORY",
                     "page-change guidance is translated");
        if (language == i18n::Language::japanese)
            require (i18n::tr ("Measurements saved; waiting for Kirin OS audio (auto link)") != "Measurements saved; waiting for Kirin OS audio (auto link)",
                     "audio-binding guidance is translated");
        if (language == i18n::Language::japanese)
            require (i18n::tr ("No new PRE processing; DAW may pause it (POST)") != "No new PRE processing; DAW may pause it (POST)",
                     "PRE processing guidance is translated");
        if (language == i18n::Language::japanese)
            for (const auto& item : notices)
                if (item.text.startsWith ("Waiting up to 10 s, then "))
                    require (i18n::tr (item.text) != item.text, "automatic wait guidance is translated");
        if (language == i18n::Language::japanese)
            for (const auto* text : { "Before a realtime bounce, press END and wait for the level to return",
                                      "Press END to finish the current comparison, then try again" })
                require (i18n::tr (text) != text, "comparison instructions are translated");
        for (const auto& item : notices)
            inventory += juce::String (static_cast<int> (language)) + "\t" + item.text + "\t"
                + text_style::shownText (item.text) + "\n";
        for (int width : { 300, 375, 450, 600, 750, 900 })
        {
            if (!shard.owns (widthCase++)) continue;
            for (bool chain : { false, true })
            for (int session : { 0, 1, 2 }) // listening, entry refusal / END, held POST attenuation
            for (const auto& item : notices)
            {
                if (session != 0 && width > 450 && ! listen_text::isMatchSpanNotice (item.text)
                    && ! item.text.endsWith (" QUEUED / REMOVE A TARGET TO CONTINUE")
                    && item.text != "Offline export: wait for POST to return, then press again"
                    && item.text != live_compare_ui::bypassHoldsReturnNotice
                    && item.text != live_compare_ui::tailBypassNotice && item.text != live_compare_ui::tailOfflineNotice
                    && item.text != "Cannot write to folder. Check access."
                    && item.text != "2MIX has no DRUM; showing TIME / HISTORY"
                    && item.text != "Measurements saved; waiting for Kirin OS audio (auto link)"
                    && item.text != "No new PRE processing; DAW may pause it (POST)"
                    && ! item.text.startsWith ("Waiting up to 10 s, then ")
                    && item.text != "Before a realtime bounce, press END and wait for the level to return"
                    && item.text != "Press END to finish the current comparison, then try again") continue;
                named.setFeedback ({});
                named.setSize (width, width * 2 / 3);
                named.setChainReadout (chain ? "CHAIN LOAD 100% / 100%" : "", true);
                observatory::LiveCompareFooter footer;
                footer.entryEnabled = true;
                footer.active = session == 0;
                if (footer.active) footer.heard = observatory::HeardSide::post;
                footer.postHeldTenthsDb = session == 2 ? -240 : 0;
                footer.preSelected = footer.preWaiting = true;
                footer.recoveryHelp = item.text.toRawUTF8();
                named.setLiveCompareFooter (footer);
                const auto originalBody = named.analysisBodyBounds();
                const auto originalStrip = named.statusStripBounds();
                const auto originalNow = named.liveNowBounds();
                named.setFeedback (item.text);
                if (session == 0 && (named.analysisBodyBounds() != originalBody || named.liveNowBounds() != originalNow))
                    std::cerr << "LISTEN moved: body " << originalBody.toString() << " -> " << named.analysisBodyBounds().toString()
                              << " now " << originalNow.toString() << " -> " << named.liveNowBounds().toString()
                              << " folded=" << named.statusStripFolded() << '\n';
                if (session == 0)
                    require (! originalBody.isEmpty() && named.analysisBodyBounds() == originalBody
                             && named.liveNowBounds() == originalNow
                             && (named.statusStripFolded() || (named.statusStripBounds() == originalStrip
                                 && ! originalStrip.intersects (originalBody) && ! originalStrip.intersects (originalNow))),
                             "LISTEN keeps the graph, hearing label and notice fixed and separate");
                FeedbackStrip strip;
                strip.setBounds (named.statusStripBounds());
                strip.setPresentationContext (named.presentationContext()); strip.setFeedback (item.text);
                auto& painted = named.statusStripFolded() ? static_cast<juce::Component&> (strip)
                                                         : named.feedbackDetailsAnchor();
                text_style::ShownTextLog actual;
                const auto pixels = painted.createComponentSnapshot (painted.getLocalBounds());
                const auto room = painted.getLocalBounds().reduced (named.statusStripFolded() ? 6 : 3,
                                                                    named.statusStripFolded() ? 0 : 1);
                const auto font = footer_notice_font::fontForText (named.presentationContext(), item.text, room.getWidth());
                if (session == 0 && &item == &notices.front())
                    std::cout << "LISTEN width=" << width << " language=" << static_cast<int> (language)
                              << " chain=" << chain << " text=" << room.toString() << '\n';
                if (item.text == "Cannot write to folder. Check access." || item.text == "2MIX has no DRUM; showing TIME / HISTORY"
                    || item.text == "Measurements saved; waiting for Kirin OS audio (auto link)"
                    || item.text == "No new PRE processing; DAW may pause it (POST)"
                    || item.text.startsWith ("Waiting up to 10 s, then ")
                    || item.text == "Before a realtime bounce, press END and wait for the level to return"
                    || item.text == "Press END to finish the current comparison, then try again")
                    require (font.getHeight() >= 14.0f, "storage guidance is readable at every size");
                const bool complete = pixels.isValid()
                    && withoutWhitespace (actual.texts().joinIntoString ("")) == withoutWhitespace (text_style::shownText (item.text))
                    && text_style::shownWrappedHeight (item.text, font, room.getWidth()) <= room.getHeight() + 0.5f;
                if (!complete)
                {
                    ++clipped;
                    failures.addIfNotAlreadyThere ("LISTEN " + juce::String (static_cast<int> (language)) + "/"
                        + juce::String (width) + "/session" + juce::String (session)
                        + (chain ? "/chain " : " ") + item.text);
                }
                for (const auto* id : { "observatory-live-pre", "observatory-live-post", "observatory-live-end", "observatory-menu" })
                    if (const auto* action = named.findChildWithID (id); action && action->isVisible())
                        require (!action->getBounds().intersects (named.statusStripBounds()), "notice never covers LISTEN controls");
                if (!named.statusStripFolded())
                    require (!named.analysisBodyBounds().intersects (named.statusStripBounds()), "notice reserves analysis space");
                if (previewDir.isNotEmpty() && session == 0 && listen_text::previewNotice (item.text))
                {
                    auto snapshot = named.createComponentSnapshot (named.getLocalBounds());
                    if (named.statusStripFolded()) { juce::Graphics g (snapshot); g.drawImageAt (pixels, strip.getX(), strip.getY()); }
                    auto file = juce::File (previewDir).getChildFile ("footer" + previewTag + "-" + juce::String (namedCount) + ".png");
                    auto out = file.createOutputStream();
                    require (out && out->setPosition (0) && out->truncate().wasOk()
                        && juce::PNGImageFormat().writeImageToStream (snapshot, *out), "footer preview saved");
                }
                named.setFeedback ({});
                require (named.analysisBodyBounds() == originalBody, "clearing notice restores analysis space");
                ++namedCount;
            }
            for (const auto& item : blindCases)
            {
                if (width > 450 && ! (item.state.stage == live_compare::BlindStage::failed
                    && item.state.waiting == live_compare::MatchFailure::notProven && item.state.prolongedWait)) continue;
                blind.setSize (width, width * 2 / 3); blind.setState (item.state, item.playing, item.post);
                const auto pixels = blind.createComponentSnapshot (blind.getLocalBounds());
                require (pixels.isValid(), "BLIND screen rendered");
                for (auto* child : blind.getChildren())
                {
                    if (!child->isVisible()) continue;
                    require (blind.getLocalBounds().contains (child->getBounds()), "BLIND controls inside screen");
                    if (auto* label = dynamic_cast<juce::Label*> (child))
                    {
                        const auto room = label->getBorderSize().subtractedFrom (label->getLocalBounds());
                        if (shownLabelHeight (*label) > room.getHeight() + 0.5f || !listen_text::labelPaintsCompletely (*label))
                        {
                            ++clipped;
                            failures.addIfNotAlreadyThere ("BLIND " + juce::String (static_cast<int> (language)) + "/"
                                + juce::String (width) + " " + label->getText());
                        }
                        for (auto* other : blind.getChildren())
                            if (other != label && other->isVisible())
                                if (label->getBounds().intersects (other->getBounds()))
                                { ++clipped; failures.addIfNotAlreadyThere ("BLIND overlap " + label->getText()); }
                    }
                }
                if (previewDir.isNotEmpty() && ((item.state.stage == live_compare::BlindStage::preparing
                    && item.state.reason == live_compare::RecoveryReason::none && item.state.timingUnavailable)
                    || (item.state.stage == live_compare::BlindStage::active && item.state.trial.usedPostFallback)))
                {
                    auto out = juce::File (previewDir).getChildFile ("blind" + previewTag + "-" + juce::String (blindCount) + ".png").createOutputStream();
                    require (out && out->setPosition (0) && out->truncate().wasOk()
                        && juce::PNGImageFormat().writeImageToStream (pixels, *out), "BLIND preview saved");
                }
                ++blindCount;
            }
        }
    }
    if (previewDir.isNotEmpty())
        require (hypha::storage::writeText (juce::File (previewDir).getChildFile ("notices" + previewTag + ".tsv"), inventory), "notice inventory saved");
    for (const auto& failure : failures) std::cerr << "Clipped " << failure << '\n';
    std::cout << "All LISTEN text: " << notices.size() << " notices / " << namedCount << " cases; BLIND: "
              << blindCases.size() << " screens / " << blindCount << " cases; " << clipped << " clipped\n";
    require (clipped == 0, "all LISTEN / BLIND instructions must paint completely at the tested sizes");
}

template <typename Require>
void verifyFooterSurfaceRestoration (Require require)
{
    int cases = 0;
    for (auto language : { i18n::Language::english, i18n::Language::japanese })
    for (auto role : { observatory::Role::pre, observatory::Role::post })
    for (auto domain : { observatory::Domain::level, observatory::Domain::time,
                        observatory::Domain::frequency, observatory::Domain::space, observatory::Domain::reference })
    for (const auto preset : observatory::sizePresets)
    {
        const i18n::ScopedLanguage scoped (language);
        const std::unique_ptr<observatory::View> viewHeap (new observatory::View(role));
        auto& view = *viewHeap;
        view.setSize (preset.width, preset.height); view.setDomain (domain);
        const auto original = view.analysisBodyBounds();
        view.setFeedback ("This DAW has no verified audio clock; PRE is unavailable (POST)");
        require (!view.analysisBodyBounds().isEmpty(), "notice leaves an analysis body in every domain");
        if (!view.statusStripFolded())
            require (!view.analysisBodyBounds().intersects (view.statusStripBounds()), "notice and analysis stay separate");
        if (domain == observatory::Domain::level && preset.width >= 600)
        {
            auto* history = view.findChildWithID ("history-previous-tp");
            require (history && history->isVisible(), "history control exists before Record view");
            const auto beforeRecord = history->getBounds();
            KirinRecordDisplay record {};
            record.phase = KIRIN_RECORD_DISPLAY_FINALIZING;
            view.setRecordDisplay (record, true); view.setRecordDisplay (record, false);
            require (history->getBounds() == beforeRecord,
                     "footer reservation and Record restoration agree on history control geometry");
        }
        view.setFeedback ({});
        require (view.analysisBodyBounds() == original, "every domain restores its body after notice");
        if (domain == observatory::Domain::level && preset.width >= 600)
        {
            // A passing notice or LISTEN leaves the numbers and the handle where they were.
            for (const int position : level_split::presets)
            {
                const auto face = [&] {
                    view.createComponentSnapshot (view.getLocalBounds());
                    return juce::String (static_cast<int> (view.levelSplit.form())) + "/"
                        + juce::String (view.levelSplit.numbers()) + "/" + juce::String (view.levelSplit.getY());
                };
                view.levelSplit.setPosition (position);
                const auto quiet = face();
                const auto same = [&] (const char* stage) {
                    const auto now = face();
                    if (now != quiet)
                        std::cerr << "level split: width=" << preset.width << " position=" << position << " " << stage
                                  << " form/numbers/y " << quiet << " -> " << now << '\n';
                    require (now == quiet, "a notice does not reshape the LEVEL numbers");
                };
                view.setFeedback ("This DAW has no verified audio clock; PRE is unavailable (POST)");
                same ("notice");
                view.setFeedback ({});
                same ("cleared");
                if (role == observatory::Role::post)
                {
                    observatory::LiveCompareFooter listening; listening.active = true;
                    view.setLiveCompareFooter (listening);
                    same ("listen");
                    view.setFeedback ("This DAW has no verified audio clock; PRE is unavailable (POST)");
                    same ("listen notice");
                    view.setFeedback ({});
                    view.setLiveCompareFooter ({});
                    same ("end");
                }
            }
            view.levelSplit.setPosition (level_split::defaultPosition);
        }
        if (role == observatory::Role::post)
        {
            observatory::LiveCompareFooter live;
            const bool historyShown = domain == observatory::Domain::level && preset.width >= 600;
            if (historyShown) view.levelSplit.choose (500);
            const auto preview = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_COMPOSITE_PREVIEW_DIR", {});
            const auto checkHistory = [&] (const char* stage) -> juce::Rectangle<int> {
                if (! historyShown) return {};
                const auto image = view.createComponentSnapshot (view.getLocalBounds());
                if (preview.isNotEmpty() && stage != nullptr)
                {
                    const auto file = juce::String ("listen-") + (language == i18n::Language::japanese ? "ja-" : "en-")
                        + juce::String (preset.width) + "-" + stage + ".png";
                    const juce::File directory (preview);
                    require (directory.createDirectory().wasOk(), "LISTEN transition directory");
                    auto out = directory.getChildFile (file).createOutputStream();
                    require (out && out->setPosition (0) && out->truncate().wasOk()
                             && juce::PNGImageFormat().writeImageToStream (image, *out), "LISTEN transition image");
                }
                const auto graph = view.levelHistoryBoundsForTest();
                const auto heading = capture_history::headerFor (graph, view.levelSplit.headerExtra()).controls;
                auto* previous = view.findChildWithID ("history-previous-tp");
                const bool together = ! graph.isEmpty() && previous && previous->isVisible()
                                   && heading.contains (previous->getBounds());
                if (! together) // name the face that failed; the message below alone does not
                    std::cerr << "history controls: width=" << preset.width << " language=" << static_cast<int> (language)
                              << " stage=" << (stage != nullptr ? stage : "-") << " graph=" << graph.toString()
                              << " heading=" << heading.toString()
                              << " previous=" << (previous ? previous->getBounds().toString() : juce::String ("none"))
                              << " visible=" << (previous && previous->isVisible()) << '\n';
                require (together,
                         "LEVEL history controls use the same final body as the painted header");
                return graph;
            };
            const auto beforeListen = checkHistory ("before");
            live.active = true;
            live.heard = observatory::HeardSide::pre;
            view.setLiveCompareFooter (live);
            const auto activeGraph = checkHistory (nullptr);
            const auto listening = view.analysisBodyBounds(), now = view.liveNowBounds(), strip = view.statusStripBounds();
            for (auto heard : { observatory::HeardSide::none, observatory::HeardSide::post, observatory::HeardSide::pre })
            {
                live.heard = heard;
                view.setLiveCompareFooter (live);
                require (! now.isEmpty() && view.analysisBodyBounds() == listening && view.liveNowBounds() == now
                         && (view.statusStripFolded() || view.statusStripBounds() == strip), "a pending source keeps its place during LISTEN");
            }
            struct Notice { const char* text; const char* stage; };
            for (const auto& notice : { Notice { "MATCH on", "short" },
                                        Notice { "No MATCH: the window changed.\nPlay the passage again.", "long" },
                                        Notice { "A\nB\nC", nullptr }, Notice { "", nullptr } })
            {
                view.setFeedback (notice.text);
                require (checkHistory (notice.stage) == activeGraph, "painted history stays fixed between LISTEN notices");
                // 100% and 125% lay the strip over the page as before LISTEN; FREQ ends where that strip begins.
                require (! listening.isEmpty() && view.liveNowBounds() == now
                         && (view.statusStripFolded() || view.analysisBodyBounds() == listening),
                         "stable LISTEN geometry on every page");
                require (view.statusStripFolded() || (! listening.intersects (strip) && ! now.intersects (strip)
                         && view.statusStripBounds() == strip), "the held notice rows stay apart from the graph");
                if (preset.width >= 600)
                {
                    if (original.getHeight() - listening.getHeight() > 40)
                        std::cerr << "LISTEN takes " << original.getHeight() - listening.getHeight() << " px at " << preset.width
                                  << " language=" << static_cast<int> (language) << '\n';
                    require (original.getHeight() - listening.getHeight() <= 40, "LISTEN takes at most 40 px at 200% and 300%");
                }
            }
            view.setLiveCompareFooter ({});
            require (checkHistory ("end") == beforeListen, "END restores the painted history");
            require (view.analysisBodyBounds() == original, "END restores the page");
        }
        ++cases;
    }
    std::cout << "Footer surface restoration: " << cases << " cases\n";
}
}
