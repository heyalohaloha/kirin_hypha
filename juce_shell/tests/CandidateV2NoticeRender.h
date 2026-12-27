#pragma once
#include "../src/HyphaKirinPopupMenu.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaReferenceAppEntry.h"
#include <array>
#include <cstdlib>
namespace hypha::tests::candidate_v2_notices
{
inline juce::Image painted (juce::Component& c)
{
    juce::Image image (juce::Image::ARGB, c.getWidth(), c.getHeight(), true);
    juce::Graphics g (image);
    c.paintEntireComponent (g, true);
    return image;
}
inline bool different (const juce::Image& a, const juce::Image& b)
{
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            if (a.getPixelAt (x, y).getARGB() != b.getPixelAt (x, y).getARGB()) return true;
    return false;
}
inline juce::Image popup (const char* title, const char* detail, int w, int h)
{
    juce::Image image (juce::Image::ARGB, w, h, true);
    juce::Graphics g (image);
    auto& style = kirin_popup::appearance();
    style.drawPopupMenuBackground (g, w, h);
    style.drawPopupMenuSectionHeader (g, { 10, 8, w - 20, 32 }, i18n::tr (title));
    if (detail) style.drawPopupMenuSectionHeader (g, { 10, 45, w - 20, 52 }, i18n::tr (detail));
    return image;
}
inline bool writeIfRequested (const juce::Image& image, const juce::String& name)
{
    const auto* raw = std::getenv ("KIRIN_HYPHA_V2_NOTICE_REVIEW_DIR");
    if (raw == nullptr || *raw == 0) return true;
    const juce::File directory { raw };
    if (! directory.isDirectory()) return false; // dedicated empty output folder supplied by reviewer
    const auto file = directory.getChildFile (name + ".png");
    if (file.exists()) return false;
    juce::FileOutputStream stream (file);
    return stream.openedOk() && juce::PNGImageFormat{}.writeImageToStream (image, stream);
}
inline bool verify()
{
    using App = reference_ui::AppEntry;
    struct AppCase { const char* stem; App::Reason reason; };
    {
        App entry;
        App::Snapshot idle;
        idle.phase = App::Phase::idle;
        const i18n::ScopedLanguage en (i18n::Language::english);
        unsigned requested = entry.display (idle) ? 1u : 0u;
        const auto* selectApp = entry.findChildWithID ("reference-app-app");
        // v392-39h (HN N1601) replaced the idle line: the next action, and that audio is not saved.
        if (! selectApp || ! selectApp->getTitle().contains ("Press APP to choose an app")
            || ! selectApp->getTitle().contains ("Audio is not saved")) return false;
        for (int tick = 0; tick < 600; ++tick) requested += entry.display (idle) ? 1u : 0u;
        if (requested != 1) return false; // 60 s of unchanged editor input at nominal 10 Hz
        idle.hostLive = true;
        if (! entry.display (idle) || entry.display (idle)) return false;
        {
            const i18n::ScopedLanguage ja (i18n::Language::japanese);
            if (! entry.display (idle) || entry.display (idle)) return false;
        }
        auto retiring = idle;
        retiring.phase = App::Phase::recovering;
        retiring.awaitingAOutput = true;
        retiring.pendingReturnEpoch = 3;
        if (! entry.display (retiring) || ! entry.display (retiring)) return false;
        idle.reason = App::Reason::returned;
        if (! entry.display (idle) || entry.display (idle)) return false;
    }
    const std::array<AppCase, 2> appCases {{ {"app-rate-unsupported", App::Reason::unsupportedHostRate},
                                             {"app-rate-changed", App::Reason::hostRateChanged} }};
    for (auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage shown (language);
        for (int w : {320, 600})
        {
            const int h = w * 2 / 3;
            const juce::String tag = juce::String ("-") + (language == i18n::Language::english ? "en-" : "ja-") + juce::String (w);
            const auto collect = [&] (const juce::String& stem, const juce::Image& before, const juce::Image& after) {
                return different (before, after) && writeIfRequested (before, "n237-" + stem + "-prior-copy" + tag)
                    && writeIfRequested (after, "n237-" + stem + "-v2-fixture" + tag);
            };
            observatory::View signal (observatory::Role::post);
            signal.setVisible (true);
            signal.setSize (w, h);
            signal.setDomain (observatory::Domain::measure);
            signal.restoreMeasureMode (2);
            const auto text = [] (const char* key) { return i18n::tr (measure_face::MeasureLayout::blockText (key)); };
            signal.setSignalControls (0, false, "BLOCKED ADMISSION");
            signal.setMeasureStatusCaption (text ("BLOCKED ADMISSION"));
            const auto prior = painted (signal);
            signal.setSignalControls (0, false, "BLOCKED OFFLINE RENDER");
            signal.setMeasureStatusCaption (text ("BLOCKED OFFLINE RENDER"));
            if (! collect ("signal-offline", prior, painted (signal))) return false;
            if (! collect ("restore-pair", popup ("PRE connection", nullptr, w, h),
                          popup ("PRE connection", "Choose PRE for this restored project or preset.", w, h))) return false;
            if (! collect ("restore-measure", popup ("Measurement", nullptr, w, h),
                          popup ("Measurement", "No saved MEASURE view. Showing the default.", w, h))) return false;
            for (const auto& item : appCases)
            {
                App entry;
                entry.setVisible (true);
                entry.setSize (w, h);
                App::Snapshot state;
                state.phase = App::Phase::unavailable;
                state.reason = App::Reason::captureUnavailable;
                entry.display (state);
                const auto appBefore = painted (entry);
                state.reason = item.reason;
                entry.display (state);
                if (! collect (item.stem, appBefore, painted (entry))) return false;
            }
        }
    }
    return true;
}
}
