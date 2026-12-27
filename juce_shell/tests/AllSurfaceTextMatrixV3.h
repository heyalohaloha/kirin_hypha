#pragma once
#include "MeasureAutoTerminalGapRenderContract.h"
#include <iostream>
#include "../src/HyphaKirinPopupMenu.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaReferenceAppEntry.h"
#include "../src/HyphaReferenceComponent.h"
#include "../src/HyphaSpectrumComponent.h"
#include "../src/HyphaTextStyle.h"
#include "AppRailTypographyContract.h"
#include "ScreensReadabilityContract.h"
#include "NativeJapaneseTextMetricAudit.h"

namespace hypha::tests::all_surface_text_v3
{
inline bool report (const juce::String& stem, const juce::String& reason)
{
    std::cerr << "surface text matrix " << stem.toStdString() << ": " << reason.toStdString() << '\n';
    return false;
}

inline bool writeImage (const juce::Image& image, const juce::String& name)
{
    const auto output = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_ALL_SURFACE_V3_REVIEW_DIR", {});
    if (output.isEmpty()) return true;
    const juce::File directory (output);
    if (! directory.isDirectory()) return report (name, "review output is not a directory");
    const auto file = directory.getChildFile (name + ".png");
    if (file.exists()) return report (name, "existing review image will not be overwritten");
    juce::FileOutputStream stream (file);
    return (stream.openedOk() && juce::PNGImageFormat{}.writeImageToStream (image, stream))
        || report (name, "PNG open/write failed");
}

// Only compare siblings in parent coordinates and controls that receive input.
// Whole-view ShownTextLog contains child-local coordinates and cannot prove
// pairwise overlap across components or distinguish fully fitted JUCE strings.
inline juce::String controlLayoutError (const juce::Component& parent)
{
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> rows;
    for (auto* child : parent.getChildren())
    {
        if (! child->isVisible() || child->getBounds().isEmpty()) continue;
        if (dynamic_cast<juce::Button*> (child) != nullptr
            || dynamic_cast<juce::ComboBox*> (child) != nullptr)
        {
            const auto area = child->getBounds();
            const auto id = child->getComponentID().isNotEmpty() ? child->getComponentID() : child->getName();
            if (! parent.getLocalBounds().contains (area))
                return "control outside parent: " + id + " " + area.toString();
            for (const auto& other : rows)
                if (area.reduced (1).intersects (other.first.reduced (1)))
                    return "sibling controls overlap: " + id + " / " + other.second;
            rows.emplace_back (area, id);
        }
        if (const auto nested = controlLayoutError (*child); nested.isNotEmpty()) return nested;
    }
    return {};
}

// APP's status paint also runs in a clipped production rail, not just the
// whole-height AppEntry fixture. Verify the actual production geometry for
// all rails where the paint switch allows the two-line block.
inline bool verifyAppStatusRail (const juce::String& stem, int width)
{
    const bool wide = width >= 520, large = width >= 720;
    const auto heading = large ? 32.f : wide ? 23.f : width >= 360 ? 17.f : 14.f;
    const auto label = large ? 19.f : wide ? 16.f : 12.f;
    const int first = int (heading + label + 4.f);
    for (int h = first; h <= first + 24; ++h)
    {
        const juce::Rectangle<int> rail (6, 3, width - 12, h);
        const auto box = reference_ui::appStatusBlock (rail, heading, label, wide);
        if (! rail.contains (box) || box.getWidth() != rail.getWidth()
            || box.getHeight() < int (heading + label + 4.f))
            return report (stem, "APP status box clips adjacent controls or cannot fit both text rows");
    }
    return true;
}

inline bool verifyRequiredCaption (juce::Component& page, const char* id, const juce::String& label,
                                    const juce::String& stem, int scale)
{
    // Snapshot the control itself: these receipts use one local coordinate
    // space. Never compare child-local ShownTextLog coordinates across labels.
    auto* button = dynamic_cast<juce::Button*> (page.findChildWithID (id));
    if (! button || button->getBounds().isEmpty() || ! button->isVisible())
        return report (stem, juce::String ("required visible caption missing: ") + id);
    text_style::ShownTextLog ink;
    (void) button->createComponentSnapshot (button->getLocalBounds(), true, float (scale));
    for (int i = 0; i < ink.texts().size(); ++i)
        if (ink.texts()[i] == label)
        {
            const auto rect = ink.areas()[static_cast<std::size_t> (i)];
            if (! ink.hasOverwideLine (label) && ! rect.isEmpty() && rect.getHeight() >= 10.0f
                && button->getLocalBounds().toFloat().contains (rect)) return true;
        }
    return report (stem, juce::String ("required caption clipped, too small or elided: ") + id);
}

inline bool saveRow (juce::Component& page, const juce::String& stem, int scale)
    {
        text_style::ShownTextLog paint;
        const auto rect = page.getLocalBounds();
        const auto png = page.createComponentSnapshot (rect, true, float (scale));
        if (! png.isValid() || png.getWidth() != rect.getWidth() * scale
            || png.getHeight() != rect.getHeight() * scale) return report (stem, "raster bounds mismatch");
        if (paint.texts().isEmpty()) return report (stem, "no text paint receipt");
        if (const auto geometry = controlLayoutError (page); geometry.isNotEmpty())
            return report (stem, geometry);
        return native_japanese_metrics::print (page, stem) && writeImage (png, "n263-" + stem);
}

inline bool verifyOtherSurfaces()
{
    using D = observatory::Domain;
    if (! screens_readability::verify()) return false;
    // Negative fixture: diagnostics still reject a geometrically invalid input control.
    {
        juce::Component bounds;
        juce::TextButton outside ("fixture");
        bounds.setSize (50, 50); bounds.addAndMakeVisible (outside);
        outside.setBounds (40, 40, 20, 20);
        if (! controlLayoutError (bounds).startsWith ("control outside parent"))
            return report ("geometry self-check", "out-of-parent fixture was not rejected");
    }
    // A receipt can contain the original complete text even if JUCE ellipsizes it.
    {
        juce::Image tiny (juce::Image::ARGB, 64, 24, true);
        juce::Graphics graphics (tiny);
        text_style::ShownTextLog log;
        auto label = juce::String ("MEASUREMENT");
        text_style::drawText (graphics, label, juce::Rectangle<int> (1, 1, 3, 20), juce::Justification::centredLeft);
        if (! log.hasOverwideLine (text_style::shownText (label)))
            return report ("caption negative control", "oversize single-line glyph run was accepted");
        log.clear();
        if (log.hasOverwideLine (text_style::shownText (label)))
            return report ("caption negative control", "old failure survived clear");
    }
    for (const auto lang : {i18n::Language::english, i18n::Language::japanese})
    {
        const i18n::ScopedLanguage scoped (lang);
        const auto tag = juce::String (lang == i18n::Language::english ? "en-" : "ja-");
        for (const int w : {300,320,360,375,450,600,750,900})
            for (const int scale : {1,2})
            {
                const int h = w * 2 / 3;
                const auto suffix = "-" + tag + juce::String (w) + "-" + juce::String (scale) + "x";
                observatory::View shell (observatory::Role::post);
                shell.setVisible (true);
                shell.setSize (w, h);
                for (const auto row : {std::pair{D::level,"LEVEL"},std::pair{D::time,"TIME"},std::pair{D::space,"SPACE"}})
                {
                    shell.setDomain (row.first);
                    if (! saveRow (shell, juce::String (row.second) + suffix, scale)) return false;
                }
                shell.setDomain (D::level);
                shell.setManualHybridVuVisible (true);
                if (! saveRow (shell, "VU" + suffix, scale)) return false;
                shell.setManualHybridVuVisible (false);

                SpectrumComponent freq;
                freq.setPresentationContext (presentation::forEditor (w, h));
                freq.setVisible (true); freq.setSize (w,h); freq.setSignalActive (true);
                if (! saveRow (freq, "FREQ" + suffix, scale)) return false;
                reference_ui::Component ref;
                ref.setPresentationContext (presentation::forEditor (w,h));
                ref.setVisible (true); ref.setSize (w-12,h-54);
                ref.setState (reference_ui::State {});
                if (! saveRow (ref, "Reference" + suffix, scale)) return false;

            }
    }
    return true;
}

enum class Scope { all, otherSurfaces, measureApp };
inline bool verify (Scope scope = Scope::all)
{
    if (! native_japanese_metrics::textReceiptContract()) return report ("native text audit", "width or ellipsis control");
    if (scope != Scope::measureApp && ! verifyOtherSurfaces()) return false;
    if (scope == Scope::otherSurfaces) return true;
    if (! verifyAutoTerminalGapLabels()) return report ("MEASURE AUTO", "terminal gap captions missing or mixed with the next action");
    using D = observatory::Domain;
    // Include each button's lightest reachable blend, not only the outer BG.
    // The contrast contract is for the opaque core, not every antialiased pixel.
    const auto outline = reference_ui::appAvailableControlOutline();
    for (const auto hue : { COL_FLORA_BR, COL_SPECTRUM_DELTA_BR,
                            COL_SPECTRUM_DELTA_BR.withMultipliedSaturation (4.5f) })
    {
        const auto blend = BG.interpolatedWith (hue, .26f);
        const auto base = reference_ui::contrastRatio (outline, BG);
        const auto mixed = reference_ui::contrastRatio (outline, blend);
        const auto text = reference_ui::contrastRatio (hue, blend);
        if (base < 3.0f || mixed < 3.0f || text < 4.5f)
            return report ("APP contrast hue=" + hue.toString(), juce::String (base) + "/"
                + juce::String (mixed) + "/" + juce::String (text) + " expected >=3/3/4.5");
    }

    for (const auto lang : {i18n::Language::english, i18n::Language::japanese})
    {
        const i18n::ScopedLanguage scoped (lang);
        const auto tag = juce::String (lang == i18n::Language::english ? "en-" : "ja-");
        for (const int w : {300,320,360,375,450,600,750,900})
            for (const int scale : {1,2})
            {
                const int h = w * 2 / 3;
                const auto suffix = "-" + tag + juce::String (w) + "-" + juce::String (scale) + "x";
                if (! verifyAppStatusRail ("APP-compact-status" + suffix, w)) return false;
                observatory::View shell (observatory::Role::post);
                shell.setVisible (true);
                shell.setSize (w, h);
                shell.setDomain (D::measure);
                for (auto mode : {0u,1u,2u})
                {
                    shell.restoreMeasureMode (std::uint8_t (mode));
                    const auto label = mode == 0 ? "MEASURE-AUTO" : mode == 1 ? "MEASURE-SOUND" : "MEASURE-SIGNAL";
                    if (! saveRow (shell, juce::String (label) + suffix, scale)) return false;
                }
                // Exercise ordinary SIGNAL controls, not only the empty selection.
                // The result is a UI fixture and grants no native call or audio.
                {
                    using namespace measure_face;
                    const auto isVisible = [&shell] (const juce::String& id) {
                        const auto* button = shell.findChildWithID (id);
                        return button != nullptr && button->isVisible() && ! button->getBounds().isEmpty();
                    };
                    const auto check = [&] (const char* label, bool start, bool plan, bool details, bool series) {
                        const auto stem = juce::String ("SIGNAL-PLAN-") + label + suffix;
                        if (! isVisible ("measure-signal-stop") || ! isVisible ("measure-auto")
                            || ! isVisible ("measure-sound") || ! isVisible ("measure-signal")
                            || isVisible ("measure-signal-start") != start
                            || isVisible ("measure-plan") != plan
                            || isVisible ("measure-series") != series
                            || isVisible ("measure-lock") != details || isVisible ("measure-repeat") != details)
                            return report (stem, "wrong visible controls for plan phase");
                        // Check the actual local child bounds and exact painted
                        // heading, because the latter is not a hit-test component.
                        const auto* planControl = shell.findChildWithID ("measure-plan");
                        {
                            text_style::ShownTextLog labels;
                            (void) shell.createComponentSnapshot (shell.getLocalBounds(), true, float (scale));
                            bool paintedHeading = false;
                            for (int i = 0; i < labels.texts().size(); ++i)
                            {
                                auto text = labels.texts()[i];
                                // SignalPlanPainter: the compact and empty panes, then the wide plan.
                                if (! text.startsWith (juce::String::fromUTF8 (u8"試験音の計画"))
                                    && ! text.startsWith ("Test signal plan") && ! text.startsWith ("Test plan")) continue;
                                paintedHeading = true;
                                if (plan && planControl && labels.areas()[static_cast<std::size_t> (i)].intersects (
                                        planControl->getBounds().toFloat()))
                                    return report (stem, "SIGNAL PLAN heading overlaps the PLAN action");
                            }
                            if (plan && ! paintedHeading) return report (stem, "SIGNAL PLAN heading not painted");
                        }
                        int visibleFamilies = 0;
                        for (int i = 0; i < 8; ++i)
                        {
                            const auto* family = shell.findChildWithID ("measure-family-" + juce::String (i));
                            if (family && family->isVisible())
                            {
                                ++visibleFamilies;
                                if (family->getHeight() < 16) return report (stem, "family row too short");
                            }
                        }
                        if ((! details && visibleFamilies != 0) || (w <= 360 && visibleFamilies != 0))
                            return report (stem, "family rows must fit together or remain in PLAN");
                        if (auto error = controlLayoutError (shell); error.isNotEmpty()) return report (stem, error);
                        if (plan)
                        {
                            if (planControl == nullptr || planControl->getTitle().isEmpty()
                                || planControl->getDescription().isEmpty()
                                || planControl->getExplicitFocusOrder() <= 0)
                                return report (stem, "PLAN label or keyboard target was lost");
                        }
                        return saveRow (shell, stem, scale);
                    };
                    shell.restoreMeasureMode (2u);
                    shell.setSignalSnapshot ({});
                    if (! check ("before", true, true, false, false)) return false;
                    AutoSnapshot autoFixture;
                    autoFixture.run = 81;
                    shell.setAutoSnapshot (autoFixture);
                    SignalSnapshot plan;
                    plan.selection.origin = { 81, 1 };
                    plan.selection.plan = 91;
                    plan.selection.sampleRate = 48000;
                    plan.selection.buffer = 256;
                    plan.selection.repeats = 1;
                    plan.selection.host = "UI fixture";
                    plan.selection.format = "AU";
                    plan.selection.family = "RESPONSE";
                    plan.selection.locked = false;
                    plan.selection.segments.push_back ({ Wave::sine, 1000.0, 1000.0, -18.0, 4800, 0, "L/R" });
                    if (! plan.selection.usable()) return report ("SIGNAL fixture", "invalid prepared layout state");
                    plan.plans.push_back (plan.selection);
                    shell.setSignalSnapshot (plan);
                    if (! check ("selected", false, true, true, false)) return false;

                    ResultSeries receipt;
                    receipt.origin = plan.selection.origin;
                    receipt.plan = plan.selection.plan;
                    receipt.revision = receipt.trial = 1;
                    receipt.qualified = true;
                    receipt.metric = Metric::phaseRad;
                    receipt.unit = "rad"; receipt.reference = "RAW"; receipt.band = "L/R";
                    SampleBin point;
                    point.x = 1000.0; point.pre = 0.1; point.post = 0.2; point.delta = 0.1; point.coherent = true;
                    receipt.bins.push_back (point);
                    plan.results.push_back (receipt);
                    plan.viewingPlan = false;
                    shell.setSignalSnapshot (plan);
                    if (! check ("result", false, false, false, true)) return false;
                    auto* swap = dynamic_cast<juce::Button*> (shell.findChildWithID ("measure-series"));
                    if (! swap || ! swap->onClick) return report ("SIGNAL fixture", "missing result/PLAN action");
                    swap->onClick();
                    if (! check ("view-plan", false, true, true, true)) return false;
                    shell.setSignalSnapshot ({});
                    shell.setAutoSnapshot ({});
                }
                reference_ui::AppEntry app;
                const auto context = presentation::forEditor (w, h);
                app.setPresentationContext (context);
                if (app.getPresentationContext() != context)
                    return report ("APP" + suffix, "presentation context changed");
                app.setVisible (true); app.setSize (w,h);
                reference_ui::AppEntry::Snapshot state;
                state.twoMix = true;
                using Phase = reference_ui::AppEntry::Phase;
                using Reason = reference_ui::AppEntry::Reason;
                struct AppCase { Phase phase; Reason reason; const char* label; };
                for (const auto row : {
                        AppCase {Phase::idle, Reason::none, "choose"},
                        AppCase {Phase::idle, Reason::returned, "returned"},
                        AppCase {Phase::idle, Reason::stopped, "stopped"},
                        AppCase {Phase::unavailable, Reason::hostRateChanged, "rate-changed"},
                        AppCase {Phase::unavailable, Reason::unsupportedHostRate, "native-rate"},
                        AppCase {Phase::unavailable, Reason::noSignal, "source-silence"},
                        AppCase {Phase::unavailable, Reason::permission, "permission"},
                        AppCase {Phase::unavailable, Reason::protectedAudio, "protected-source"},
                        AppCase {Phase::unavailable, Reason::closed, "app-closed"},
                        AppCase {Phase::unavailable, Reason::helperExited, "helper-closed"},
                        AppCase {Phase::unavailable, Reason::level, "match-limited"},
                        AppCase {Phase::unavailable, Reason::owner, "interrupted"},
                        AppCase {Phase::unavailable, Reason::startFailure, "start-rejected"},
                        AppCase {Phase::unavailable, Reason::captureUnavailable, "capture-unavailable"},
                        AppCase {Phase::unavailable, Reason::windowsOutputInvalidated, "windows-route"},
                        AppCase {Phase::unavailable, Reason::outputDeviceChanged, "mac-device"},
                        AppCase {Phase::unavailable, Reason::deadline, "deadline"},
                        AppCase {Phase::unavailable, Reason::noEligibleAppListed, "no-eligible-app"},
                        AppCase {Phase::recovering, Reason::none, "recovering"}
                    })
                {
                    state.phase = row.phase;
                    state.reason = row.reason;
                    app.display (state);
                    auto* control = dynamic_cast<juce::Button*> (app.findChildWithID ("reference-app-app"));
                    const auto* daw = app.findChildWithID ("reference-app-daw");
                    const auto* opts = app.findChildWithID ("reference-app-options");
                    if (! daw || ! control || ! opts || daw->getExplicitFocusOrder() != 1
                        || control->getExplicitFocusOrder() != 2 || opts->getExplicitFocusOrder() != 3
                        || control->getTooltip().isEmpty()
                        || control->getTitle() != i18n::tr ("APP: %1").replace ("%1", hypha::app_compare::routeRecoveryMatchKey (row.reason, false)
                            ? i18n::tr (hypha::app_compare::routeRecoveryMatchKey (row.reason, false)) : control->getTooltip()))
                        return report (juce::String ("APP-") + row.label + suffix, "control/focus/description mismatch");
                    const auto stem = juce::String ("APP-") + row.label + suffix;
                    // Names may be intentionally ellipsized, but the fixed DAW
                    // return action cannot be substituted by an accessible-only title.
                    if (! verifyRequiredCaption (app, "reference-app-daw", "DAW", stem, scale)
                        || ! saveRow (app, stem, scale)) return false;
                    if (row.reason != Reason::none)
                    {
                        if (row.phase == Phase::idle) state.phase = Phase::recovering;
                        for (const bool awaiting : {false, true})
                        {
                            state.pendingReturnEpoch = 5;
                            state.awaitingAOutput = awaiting;
                            app.display (state);
                            if (control->isEnabled() || control->getTitle() != i18n::tr ("APP: %1").replace ("%1", control->getTooltip())
                                || control->getDescription() != control->getTooltip())
                                return report ("APP return" + suffix, "waiting action or conflicting reason");
                            const auto stage = awaiting ? "-awaiting-" : "-epoch-";
                            if (! saveRow (app, juce::String ("APP-") + row.label + stage + suffix, scale)) return false;
                        }
                        state.pendingReturnEpoch = 0;
                        state.awaitingAOutput = false;
                    }
                }

                // Independently cover the three actual button paints in the five normal
                // states. Enabled state and accessible title are checked even when muted.
                if (w == 300 || w == 375 || w == 450 || w == 600 || w == 900)
                {
                    for (const auto rail : { AppCase {Phase::idle, Reason::none, "before-choice"},
                        AppCase {Phase::matching, Reason::none, "matching-64"},
                        AppCase {Phase::listening, Reason::none, "matched"},
                        AppCase {Phase::idle, Reason::stopped, "stopped-idle"},
                        AppCase {Phase::idle, Reason::returned, "returned-idle"} })
                    {
                        reference_ui::AppEntry::Snapshot specimen;
                        specimen.phase = rail.phase;
                        specimen.reason = rail.reason;
                        const bool matching = rail.phase == Phase::matching;
                        const bool complete = rail.phase == Phase::listening;
                        specimen.hostLive = specimen.dawSignal = specimen.twoMix = true;
                        if (matching || complete)
                        {
                            specimen.selectedPid = 42;
                            specimen.generation = 1;
                            specimen.appSignal = specimen.appFrameReceived = true;
                            specimen.matchPercent = matching ? 64 : 100;
                            specimen.hearingApp = complete;
                            const auto name = lang == i18n::Language::japanese ? u8"試験アプリ" : "Test audio app";
                            std::copy_n (name, std::char_traits<char>::length (name), specimen.selectedName.begin());
                        }
                        if (rail.reason == Reason::stopped) specimen.hostLive = specimen.dawSignal = false;
                        if (rail.reason == Reason::returned) specimen.aOutputConfirmed = true;
                        app.display (specimen);
                        const auto stem = juce::String ("APP-rail-") + rail.label + suffix;
                        const auto* opts = app.findChildWithID ("reference-app-options");
                        const auto* daw = app.findChildWithID ("reference-app-daw");
                        const auto* entry = app.findChildWithID ("reference-app-app");
                        if (! opts || ! daw || ! entry || opts->isEnabled() != (matching || complete)
                            || daw->isEnabled() != (matching || complete)
                            || entry->isEnabled() == (matching || complete)
                            || opts->getTitle() != i18n::tr ("Compare menu"))
                            return report (stem, "APP action/accessible title unexpectedly changed");
                        if (! reference_ui::AppButtonTypographyAudit::verify (app, stem, scale)
                            || ! saveRow (app, stem, scale)) return false;
                        if (rail.phase == Phase::idle && rail.reason == Reason::none
                            && ! reference_ui::AppButtonTypographyAudit::verifyIdleNextAction (*entry))
                            return report (stem, "APP first action translated in accessible name and description");
                    }
                }

                // Actual APP status rail: completed historical match while listening to DAW.
                // The short label must be drawn without relying on JUCE truncation.
                {
                    auto prior = state;
                    prior.phase = Phase::listening;
                    prior.reason = Reason::none;
                    prior.twoMix = prior.hostLive = prior.appSignal = prior.dawSignal = prior.appFrameReceived = true;
                    prior.generation = 71;
                    prior.selectedPid = 42;
                    prior.hearingApp = prior.awaitingAOutput = prior.matchPaused = false;
                    prior.pendingReturnEpoch = 0;
                    prior.initialAppGainKnown = true;
                    prior.matchPercent = 100;
                    prior.originalWindowTicksPerSource = app_compare::matchWindowTicks;
                    app.display (prior);
                    text_style::ShownTextLog log;
                    const auto stem = "APP-match-history-size" + suffix;
                    const auto image = app.createComponentSnapshot (app.getLocalBounds(), true, float (scale));
                    if (! image.isValid() || ! writeImage (image, "app-history-" + stem)) return false;
                    const auto cue = i18n::tr ("Last match kept: DAW");
                    if (! log.texts().contains (cue) || log.hasOverwideLine (cue))
                        return report (stem, "historical APP cue not fully visible");
                    if (! reference_ui::AppButtonTypographyAudit::verifyPriorWithMissingInput (app, prior, scale))
                        return report (stem, "previous-match copy must fit and agree with its accessible description");
                }
                for (auto mode : {0u, 2u})
                {
                    shell.setDomain (D::measure);
                    shell.restoreMeasureMode (std::uint8_t (mode));
                    const auto which = mode == 0 ? "AUTO-" : "SIGNAL-";
                    for (const auto row : {
                            std::pair {"Stop DAW playback first", "playing"},
                            std::pair {"DAW audio timing unverified. Stop playback, select the measurement track and wait for Start.", "clock-help"},
                            std::pair {"Audio output in use. Wait for audition, recording or render to end; then wait for Start.", "output-busy"},
                            std::pair {"Test signal path unverified. Check PRE then POST on the same track; wait for Start.", "path-help"},
                            std::pair {"DAW audio timing unavailable. Reselect the measurement track.", "clock"},
                            std::pair {"No stopped audio processing. Select the empty measurement audio track; keep the DAW stopped.", "callback"},
                            std::pair {"REAPER is not sending audio while stopped. Keep REAPER in front: it can close its audio device while another app is in front. Then check Preferences > Audio > Playback > Run FX when stopped.", "reaper-stopped"},
                            std::pair {"No stopped audio from Cubase. Turn on Monitor on this track. If it stays, open Settings > Plug-ins > Advanced and turn off \"Suspend VST 3 Plug-in Processing When no Audio Signals are Received\" if enabled.", "cubase-stopped"},
                            std::pair {"No stopped audio from Studio Pro. Check PRE and POST in the standard monitoring path. On Windows, keep Studio Pro in front.", "studio-stopped"},
                            std::pair {"No stopped audio from Sonar/Cakewalk. Audio Engine on; Playback and Recording: Always Stream Audio Through FX. Keep playback stopped.", "sonar-stopped"},
                            std::pair {"Wait for SIGNAL output to return before rendering.", "return"}
                        })
                    {
                        shell.setMeasureStatusCaption (row.first);
                        if (! saveRow (shell, juce::String (which) + row.second + suffix, scale)) return false;
                    }
                    shell.setMeasureStatusCaption ({});
                }

                juce::Image menu (juce::Image::ARGB,w*scale,h*scale,true);
                juce::Graphics graphics (menu);
                graphics.addTransform (juce::AffineTransform::scale (float (scale)));
                auto& style = kirin_popup::appearance();
                style.drawPopupMenuBackground (graphics,w,h);
                style.drawPopupMenuSectionHeader (graphics,{8,8,w-16,38},i18n::tr ("Measurement"));
                style.drawPopupMenuSectionHeader (graphics,{8,53,w-16,44},i18n::tr ("Release SIGNAL output now"));
                if (! writeImage (menu, "n263-MENU" + suffix)) return false;
            }
    }
    return true;
}
}
