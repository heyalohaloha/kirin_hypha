#pragma once
#include "app_compare/PostAppInPlaceMatch.h"
#include "HyphaKirinPopupMenu.h"
#include "HyphaAppRailTypography.h"
#include "HyphaCompareMenuItems.h"
#include "HyphaReferenceAppNameLine.h"
#include "HyphaLanguage.h"
#include "HyphaReferenceAppLevels.h"
#include "HyphaReferenceAppChoose.h"
#include "HyphaObservatoryButton.h"
#include "HyphaTheme.h"
#include "app_compare/AppCompareOsSupport.h"
#include "app_compare/PostAppIcon.h"
#include "app_compare/PostHelperRefControl.h"
#include "app_compare/AppCompareMatch.h"
#include "app_compare/AppMatchStatusCopy.h"
#include "app_compare/AppRouteRecoveryCopy.h"
#include "app_compare/PostAppReceiptText.h"
#include <algorithm>
namespace hypha::reference_ui
{
// Visual: distinguish an actionable APP rail button even when it is not
// selected. Keep its gradient, source hue and disabled outline intact.
inline juce::Colour appAvailableControlOutline() noexcept
{
    return COL_MUTED.interpolatedWith (COL_NORMAL, .45f);
}

// The compact rail can be taller than the two fonts but shorter than the
// nominal padding. The centered box must never bleed onto either neighbor.
inline juce::Rectangle<int> appStatusBlock (juce::Rectangle<int> area, float heading, float label, bool wide) noexcept
{
    const auto target = int (heading + label + (wide ? 24 : 6));
    return area.withSizeKeepingCentre (area.getWidth(), juce::jmin (area.getHeight(), target));
}

class AppEntry final : public juce::Component
{
public:
    using Phase = app_compare::PostAppSnapshot::Phase;
    using Reason = app_compare::PostHelperLifecycle::Reason;
    using Action = app_compare::PostAppAction;
    using Snapshot = app_compare::PostAppSnapshot;
    void dismissEndedNotice() { if (AppEndedNotice::offers (state)) menu(); }
    std::function<void (Action)> request;
    std::function<void ()> requestUnavailable;
    std::function<void (std::uint64_t, std::int64_t)> requestInPlaceMatch;
    void setPresentationContext (presentation::Context context)
    {
        if (presentationContext == context) return;
        presentationContext = context;
        refreshRailTypography (true);
        repaint();
    }
    const presentation::Context& getPresentationContext() const noexcept { return presentationContext; }
    AppEntry()
    {
        setComponentID ("reference-app-entry");
        daw.setComponentID ("reference-app-daw");
        app.setComponentID ("reference-app-app");
        more.setComponentID ("reference-app-options");
        setFocusContainerType (FocusContainerType::keyboardFocusContainer);
        daw.setExplicitFocusOrder (1);
        app.setExplicitFocusOrder (2);
        more.setExplicitFocusOrder (3);
        for (auto* control : { &daw, &app, &more })
        {
            control->setWantsKeyboardFocus (true);
            addAndMakeVisible (*control);
        }
        daw.onClick = [this] { if (offersDaw()) send (Action::listenA); };
        app.onClick = [this] { if (const auto offer = app_compare::appSideOffer (state)) send (*offer); };
        more.onClick = [this] { menu(); };
        setupChooseApp();
    }
private:
    // The chosen app's own name, shown on the APP side and ticked in the menu (owner 12-15:
    // "どのAPPが選択されているのか分かる表示が必要").
    juce::String selectedAppName() const
    {
        const auto oneLine = oneLineAppDisplayName (state.selectedName);
        const auto* first = oneLine.data();
        const auto length = std::find (first, first + oneLine.size(), '\0') - first;
        const auto name = displayableText (juce::String::fromUTF8 (first, static_cast<int> (length)).trim());
        return name.isEmpty() && state.selectedPid>1 && state.generation
            ? hypha::i18n::tr("Selected app") : name;
    }
public:
    #include "HyphaReferenceAppMatchingText.h"
    bool display (const Snapshot& snapshot, app_compare::AppProtectionFacts protectionFacts = {})
    {
        const auto language = i18n::current();
        const auto idle = [] (const Snapshot& s) {
            return s.phase == Phase::idle && (s.reason == Reason::none || s.reason == Reason::returned
                    || s.reason == Reason::stopped) && ! s.awaitingAOutput && s.pendingReturnEpoch == 0
                && s.generation == 0 && s.selectedPid <= 1 && s.selectedName.front() == 0
                && ! s.hearingApp && ! s.matchPaused && s.matchPercent == 0;
        };
        if (hasDisplayed && displayLanguage == language && idle (state) && idle (snapshot)
            && state.replacementFailure == snapshot.replacementFailure
            && state.reason == snapshot.reason && state.twoMix == snapshot.twoMix
            && state.hostLive == snapshot.hostLive && state.dawSignal == snapshot.dawSignal
            && state.appSignal == snapshot.appSignal && state.aOutputConfirmed == snapshot.aOutputConfirmed
            && state.localDawOutputPending == snapshot.localDawOutputPending)
            return false;
        hasDisplayed = true;
        const bool languageChanged = displayLanguage != language;
        displayLanguage = language;
        if (languageChanged) resized();
       #if defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET)
        // A test clock alone enables the route fixture, not the native icon service.
        if (snapshot.selectedPid != state.selectedPid || snapshot.generation != state.generation)
            icon = snapshot.selectedPid > 1 ? app_compare::postAppIcon (snapshot.selectedPid, 36) : juce::Image {};
       #endif
        state = snapshot;
        protection = protectionHistory.observe (state, dawPlayback, protectionFacts, juce::Time::getMillisecondCounterHiRes());
        const bool rematching = app_compare::showingRematch (state);
        if (rematching) protection.nextKey = nullptr; // keep the peak indicator without suggesting another press
        matchCopy.observe (state);
        const bool appWaitEligible = state.twoMix && state.hostLive
            && (matching() || (state.phase == Phase::matching && state.matchPaused)) && matchAsk() == app_compare::MatchAsk::app
            && state.reason == Reason::none && ! state.appSignal
            && ! returningToDaw();
        appWaitingLong = appWaitHint.observe (state.generation, state.selectedPid, appWaitEligible,
            juce::Time::getMillisecondCounterHiRes(), 5000.0);
       #if JUCE_WINDOWS
        const bool eligible = state.twoMix && state.hostLive && matching() && matchAsk() == app_compare::MatchAsk::app
            && state.reason == Reason::none && state.appFrameReceived && ! state.appSignal
            && ! returningToDaw();
        audioSharingHint = silentInputHint.observe (state.generation, state.selectedPid, eligible,
                                                     juce::Time::getMillisecondCounterHiRes());
       #endif
        daw.setEnabled (offersDaw());
        unavailable::set (app, app_compare::appSideOffer (state).has_value(), state.twoMix ? "" : appNeedsTwoMixReason);
        more.setEnabled (active()); unavailable::set (more, active() || AppEndedNotice::offers (state), compareMenuRefusal (state));
        daw.setTooltip (hypha::i18n::tr (needPlayback() ? (returningToDaw() ? "Start DAW playback." : dawMatchGuidanceKey()) : "Listen to DAW."));
        auto options = hypha::i18n::tr ("Open the compare menu.");
        if (mayRematch())
            options += " " + hypha::i18n::tr ("After changing app volume, normalization, EQ or spatial audio, choose Match levels from the compare menu. Hypha does not read those settings.");
        const auto menuTitle = hypha::i18n::tr (AppEndedNotice::offers (state) ? "Close" : "Compare menu");
        more.setButtonText (menuTitle);
        more.setTitle (menuTitle);
        more.setTooltip (active() ? options : hypha::i18n::tr (AppEndedNotice::offers (state) ? "Close this notice and return to REFERENCE." : compareMenuRefusal (state)));
        more.setDescription (more.getTooltip());
        const auto* returnCopy = ordinaryReturnCopy();
        const auto explanation = [&] {
            if (! state.twoMix) return hypha::i18n::tr (appNeedsTwoMixReason);
            switch (snapshot.reason)
            {
                case Reason::permission:
                    return hypha::i18n::tr (returningToDaw() ? "App audio permission denied. Waiting for normal DAW output."
                        : "Allow APP audio capture in system settings.");
                case Reason::protectedAudio:
                    return hypha::i18n::tr (returningToDaw() ? "Protected audio cannot be compared. Waiting for normal DAW output."
                        : "Protected audio cannot be compared. Press APP to choose unprotected audio.");
                case Reason::closed:
                    return hypha::i18n::tr (returningToDaw() ? "The selected app closed."
                        : "The selected app closed. Open it again.");
                case Reason::volumeRecordsFull:
                    return hypha::i18n::tr ("Too many app volumes are waiting to be restored. Open those apps once, then press APP.");
                case Reason::volumeLevelsDiffer:
                    return hypha::i18n::tr ("The app's sound is at two different volumes. Set them to the same level in Windows Volume Mixer, then press APP.");
                case Reason::windowsOutputInvalidated:
                    return hypha::i18n::tr (returningToDaw() ? "Windows audio output disconnected."
                        : "Windows audio output disconnected.\nCheck the app playback device.");
                case Reason::helperExited:
                    if (! app_compare::appCaptureOsSupported()) return app_compare::appCaptureOsReason();
                    return hypha::i18n::tr (returningToDaw() ? "The helper app quit. Waiting for normal DAW output."
                        : "The helper app quit.");
                case Reason::deadline:
                    if (! app_compare::appCaptureOsSupported()) return app_compare::appCaptureOsReason();
                   #if JUCE_MAC
                    // Deadline does not establish sleep, output removal or permission denial.
                    // The ordinary A return is still the first independent witness.
                    return hypha::i18n::tr (returningToDaw() ? "Comparison timed out. Waiting for normal DAW output."
                        : state.hostLive ? "Comparison timed out." // the DAW is playing: do not blame it
                                         : "Comparison timed out. Wait for DAW playback to return.");
                   #else
                    return hypha::i18n::tr (returningToDaw()
                        ? "Comparison timed out. Waiting for normal DAW output."
                        : "Comparison timed out. Start playback.");
                   #endif
                case Reason::helperOutdated: return hypha::i18n::tr ("Reopen the DAW. If this stays, install Hypha again.");
                case Reason::startFailure:
                    if (! app_compare::appCaptureOsSupported()) return app_compare::appCaptureOsReason();
                    return hypha::i18n::tr (returningToDaw() ? "Comparison did not start. Waiting for normal DAW output."
                        : "Comparison did not start. Check app playback, then press APP to choose again.");
                case Reason::unsupportedHostRate: return hypha::i18n::tr ("APP comparison needs a DAW rate of 44.1, 48 or 96 kHz.");
                case Reason::hostRateChanged:
                    return hypha::i18n::tr (returningToDaw()
                        ? "The DAW restarted audio processing. Waiting for normal DAW output."
                        : "The DAW restarted audio processing.");
                case Reason::outputDeviceChanged:
                    return hypha::i18n::tr ("The Mac output device changed.");
                case Reason::appListFailed: return hypha::i18n::tr ("Could not finish loading the app list. Press APP to choose again.");
                case Reason::noEligibleAppListed: return hypha::i18n::tr ("No eligible app was listed. Open an app on this computer and press APP again.");
                case Reason::captureUnavailable:
                    if (! app_compare::appCaptureOsSupported()) return app_compare::appCaptureOsReason();
                   #if JUCE_WINDOWS
                    return hypha::i18n::tr (returningToDaw()
                        ? "Cannot get audio from the app. Waiting for normal DAW output."
                        : "Cannot get audio from the app. Check that it plays on this PC, then press APP to choose again.");
                   #else
                    return hypha::i18n::tr (returningToDaw()
                        ? "Cannot get audio from the app. Waiting for normal DAW output."
                        : "Cannot receive app audio. Its format may be unsupported. Check playback or choose another app with APP.");
                   #endif
                case Reason::level:
                    return hypha::i18n::tr (returningToDaw() ? "Level match not ready. Waiting for normal DAW output."
                        : "Level match not ready. Play a clearer passage in each source, then press APP again.");
                case Reason::noSignal:
                    return hypha::i18n::tr (returningToDaw() ? "No audio source. Waiting for normal DAW output."
                        : "No audio source is available. Play the app on this computer and try again.");
                case Reason::owner:
                    return hypha::i18n::tr (returningToDaw() ? "Comparison interrupted. Waiting for normal DAW output."
                        : "Comparison interrupted.");
                case Reason::none: case Reason::returned: case Reason::stopped: break;
            }
            if (returningToDaw()) return hypha::i18n::tr ("Wait for normal DAW output before comparing again.");
            if (state.phase == Phase::idle)
                return hypha::i18n::tr ("Press APP to choose an app. Then follow the prompts. Audio is not saved.");
            const auto current = selectedAppName();
            if (state.phase == Phase::ready && ! state.awaitingAOutput)
                return hypha::i18n::tr ("App selected. Press the app button to start comparing.");
            if (state.outputSilent) return hypha::i18n::tr ("No app audio, so the output is silent. Press DAW to hear the DAW.");
            if (const auto* step = app_compare::rematchStepKey (state, dawPlayback)) return hypha::i18n::tr (step);
            if (appWaitingLong && ! state.matchPaused)
                return hypha::i18n::tr ("No app audio is reaching Hypha. Check playback, app volume and audio permission. Choose another app from Compare menu.") + (app_compare::appSilentAsioKey (false) != nullptr ? " " + hypha::i18n::tr (app_compare::appSilentAsioKey (false)) : juce::String {});
            if (state.phase == Phase::matching && state.matchPaused) return pausedDetail (current);
            if (audioSharingHint)
                return hypha::i18n::tr ("If ASIO is using the same device, try Windows Audio or another output.");
            // Waiting is not a permission error, a timed-out capture or proof
            // of another device playing. Keep listening-time hints separate.
            if (matching() && matchAsk() == app_compare::MatchAsk::app && state.hostLive && state.selectedPid > 1 && ! state.appSignal)
                return current.isNotEmpty() ? hypha::i18n::tr ("Check that %1 is playing on this computer.").replace ("%1", current)
                    : hypha::i18n::tr ("No audio from the selected app. Check whether it is playing here or on another device.");
            if (matching() && app_compare::asksDaw (matchAsk()))
                return hypha::i18n::tr (asksApp() ? app_compare::matchAskKey (matchAsk(), true) : dawMatchGuidanceKey());
            if (needsAppPlayback()) return current.isNotEmpty() ? hypha::i18n::tr ("Play in %1").replace ("%1", current)
                : hypha::i18n::tr ("Start playback in the selected app.");
            if (const auto* waiting = app_compare::firstPairWaitingDisplayKey (state))
                return i18n::tr (waiting) + " / " + i18n::tr ("Output while matching: DAW");
            if (advancing()) return advancingDetail (current);
            if (matching()) return hypha::i18n::tr ("Preparing comparison.");
            if (state.phase == Phase::opening || state.phase == Phase::choosing) return hypha::i18n::tr ("Select an app.");
            if (state.phase == Phase::recovering) return hypha::i18n::tr ("Ending comparison.");
            const auto& name = current;
            return name.isNotEmpty() ? name : hypha::i18n::tr ("Listen to APP.");
        };
        auto appDetail = returnCopy != nullptr ? i18n::tr (returnCopy) : explanation();
        if (returnCopy == nullptr && state.volumeNeedsHand && state.phase == Phase::idle)
            appDetail = i18n::tr ("Restore that app's volume in Windows Volume Mixer.");
        if (returnCopy == nullptr)
            if (const auto* fresh = app_compare::routeRecoveryMatchKey (state.reason, returningToDaw()))
                appDetail += " " + i18n::tr (fresh);
        if (returnCopy == nullptr && protection.levelKey == nullptr && appHasSecondLine()) // 一言を描けない高さでも、説明と読み上げには残る
        {
            const auto name = selectedAppName();
            appDetail = (name.isEmpty() ? juce::String() : name + " / ") + i18n::tr ("Match levels") + "  " + appDetail;
        }
        if (returningToDaw() && (state.reason == Reason::closed
             || state.reason == Reason::windowsOutputInvalidated || state.reason == Reason::outputDeviceChanged))
            appDetail += " " + hypha::i18n::tr ("Wait for normal DAW output before comparing again.");
        if (const auto* key = app_compare::replacementFailureKey (state.replacementFailure); key && returnCopy == nullptr)
            appDetail = i18n::tr (key)
                + (state.replacementFailure == Reason::appListFailed && state.selectedPid>1
                    ? " / "+i18n::tr("Current app selection kept.") : juce::String{}) + " / " + appDetail;
        const auto initialDeficit = rematching ? juce::String {} : app_levels::initialShortfallText (state);
        if (! rematching && returnCopy == nullptr && protection.levelKey != nullptr)
        {
            const auto selected = selectedAppName();
            appDetail = selected.isEmpty() ? juce::String {} : selected + " / ";
            if (initialDeficit.isNotEmpty()) appDetail += initialDeficit;
            appDetail += (initialDeficit.isEmpty() ? juce::String {} : " ") + app_levels::protectionDescription (protection);
        }
        else if (initialDeficit.isNotEmpty()) appDetail += " " + initialDeficit;
        if (initialDeficit.isNotEmpty())
            if (const auto initialGain = app_levels::initialGainAtShortfallText (state); initialGain.isNotEmpty())
                appDetail += " " + initialGain;
        if (! state.twoMix && ! returningToDaw()) appDetail = i18n::tr (appNeedsTwoMixReason); // why it cannot be pressed
        app.setTooltip (appDetail);
        // The spoken name starts with the word on the button. After a lost route it is the next step only.
        const auto* anew = returnCopy == nullptr && ! app_compare::replacementFailureKey (state.replacementFailure)
            ? app_compare::routeRecoveryMatchKey (state.reason, returningToDaw()) : nullptr;
        app.setTitle (i18n::tr ("APP: %1").replace ("%1", anew != nullptr ? i18n::tr (anew) : appDetail));
        const auto dawDetail = returnCopy != nullptr ? i18n::tr (returnCopy) : returningToDaw()
            ? i18n::tr ("Wait for normal DAW output before comparing again.") : daw.getTooltip();
        daw.setTitle (dawDetail);
        daw.setTooltip (dawDetail); daw.setDescription (dawDetail);
        const auto matchStatus = app_compare::matchDisplay (state);
        const auto* matchHint = app_compare::matchDisplayHint (matchStatus);
        if (dawPlayback == app_compare::DawPlaybackView::stopped && state.matchPercent == 100
            && state.initialAppGainKnown && state.originalWindowTicksPerSource == app_compare::matchWindowTicks)
            matchHint = "Last match: DAW stopped";
        auto appDescription = appDetail;
        const auto volume = app_compare::directAppVolumeDisplay (state, state.hostLive, listening());
        if (returnCopy == nullptr && (volume.level || volume.heading) && state.twoMix && state.selectedPid > 1 && ! returningToDaw()
            && (state.phase == Phase::matching || state.phase == Phase::listening) && state.replacementFailure == Reason::none)
        {
            if (volume.heading != nullptr) appDescription += " " + i18n::tr (volume.heading);
            if (volume.level) appDescription += " " + i18n::tr (volume.level);
        }
        else if (! rematching && returnCopy == nullptr && matchHint != nullptr && state.hostLive && ! returningToDaw()
            && state.directVolume == Snapshot::DirectVolume::none)
            appDescription += " " + i18n::tr (matchHint);
        if (! rematching && returnCopy == nullptr && matchStatus == app_compare::MatchDisplay::current
            && dawPlayback != app_compare::DawPlaybackView::stopped && protection.levelKey == nullptr && initialDeficit.isEmpty())
            appDescription += " " + i18n::tr (matchCopy.completedKey()) + " " + i18n::tr ("The comparison values are from the last match against the DAW, not a streaming target.");
        app.setDescription (appDescription + app_levels::currentAmountDescription (state, matchCopy,
            rematching || returnCopy != nullptr || protection.levelKey != nullptr || initialDeficit.isNotEmpty()
                || dawPlayback == app_compare::DawPlaybackView::stopped, protection));
        refreshRailTypography();
        placeChooseApp();
        repaint();
        return true;
    }
    void retireWaitPresentation() noexcept
    {
        hasDisplayed = audioSharingHint = false; matchCopy = {}; protectionHistory = {}; protection = {};
        appWaitingLong = false; appWaitHint.reset();
       #if JUCE_WINDOWS
        silentInputHint.reset();
       #endif
    }
    #include "HyphaReferenceAppEntryLayout.h"
#include "HyphaReferenceAppEntryPaint.h"
private:
#include "HyphaReferenceAppEntryDimensionsPart.h"
    bool active() const noexcept
    {
        return state.generation && state.phase != Phase::hidden && state.phase != Phase::idle
            && state.phase != Phase::unavailable && state.phase != Phase::recovering;
    }
    bool mayRematch() const noexcept
    {
        return app_compare::offersInPlaceMatch (state);
    }
    bool needsAppPlayback() const noexcept
    {
        return state.twoMix && ! state.appSignal && ((matching() && asksApp())
            || (state.phase == Phase::listening && state.hearingApp)
            || (state.phase == Phase::matching && state.matchPercent == 100 && state.generation
                && state.selectedPid > 1 && state.hostLive && ! state.awaitingAOutput && asksApp()));
    }
    bool needPlayback() const noexcept
    {
        if (state.awaitingAOutput || state.rematchWaitsForDaw) return true;
        if (state.twoMix && state.phase == Phase::matching && app_compare::asksDaw (matchAsk())) return true;
        if (state.phase == Phase::recovering && ! state.aOutputConfirmed) return true;
        return state.twoMix && ! state.hostLive
            && ((state.phase == Phase::matching && ! state.matchPaused) || state.reason == Reason::deadline);
    }
    bool returningToDaw() const noexcept
    {
        return app_compare::showsAppReturnPending (state);
    }

    void send (Action action)
    {
        // A stale async menu or a keyboard activation must not offer the
        // retired APP again while its measured return is pending. A/END still work.
        if (returningToDaw() && (action == Action::choose || action == Action::change
                               || action == Action::start || action == Action::listenApp))
        { if (requestUnavailable) requestUnavailable(); return; }
        if (request) request (action);
        else if (requestUnavailable) requestUnavailable();
    }
    #include "HyphaReferenceAppEntryMenu.h"
    class Side final : public juce::Button
    {
    public:
        Side (AppEntry& parent, const char* text, int index)
            : juce::Button (text), row (parent), side (index) {}
        void paintButton (juce::Graphics& g, bool hover, bool pressed) override
        {
            const auto& s = row.state;
            const bool locked = side == 1 && ! s.twoMix;
            const bool lit = side == 1 ? row.listening() :
                side == 0 && ! s.hearingApp && ! s.outputSilent && s.hostLive && ! row.returningToDaw()
                    && (s.phase != Phase::recovering || s.aOutputConfirmed);
            const bool full = getHeight() >= 32;
            const bool pick = side == 1 && ! locked && s.phase == Phase::idle;
            const auto box = getLocalBounds().toFloat().reduced (0.75f);
            const auto hue = side == 0 ? COL_FLORA_BR : COL_SPECTRUM_DELTA_BR;
            // A pale cyan on the warm near-black base otherwise lands on grey.
            // Retain the signal dot hue, and only intensify the lit APP fill.
            const bool appLit = lit && side == 1;
            const auto tint = appLit ? hue.withMultipliedSaturation (4.5f) : hue;
            g.setColour (BG.interpolatedWith (tint, pressed ? .26f : appLit ? .20f
                                                      : lit ? .16f : hover || pick ? .09f : .035f));
            g.fillRoundedRectangle (box, 5.f);
            g.setColour (lit || pick || hasKeyboardFocus (false) ? hue
                        : isEnabled() ? appAvailableControlOutline() : COL_MUTED.withAlpha (.65f));
            g.drawRoundedRectangle (box, 5.f, 1.f);
            if (isEnabled() && hasKeyboardFocus (false))
            {
                g.setColour (COL_NORMAL.withAlpha (.9f));
                g.drawRoundedRectangle (box.reduced (2.f), 4.f, 1.f);
            }
            const auto y = box.getCentreY();
            if (side == 2)
            {
                g.setColour (isEnabled() ? COL_NORMAL : COL_TEXT_SECONDARY);
                // This button always opens choices when enabled. A finished
                // match gates the rematch item, not the button's visible name.
                const auto& caption = row.railText[2];
                if (row.menuCaptionShown)
                {
                    const auto pixels = row.railFontHeight;
                    const auto rows = app_rail::menuRows (getHeight(), pixels, caption.second.isEmpty() ? 1 : 2);
                    const auto label = caption.area.withY (rows.y).withHeight (rows.height);
                    const auto ink = isEnabled() ? COL_NORMAL : COL_TEXT_SECONDARY;
                    row.paintRailLine (g, caption.name, label, pixels, ink);
                    if (caption.second.isNotEmpty())
                        row.paintRailLine (g, caption.second, label.translated (0, rows.height), pixels, ink);
                    if (AppEndedNotice::offers (s)) return; // 「閉じる」は一覧を開かない
                    const auto cx = app_rail::caretCentre (getWidth()), half = app_rail::caretHalfWidth;
                    juce::Path caret; caret.addTriangle (cx - half, y - 1.5f, cx + half, y - 1.5f, cx, y + 2.f);
                    g.fillPath (caret); return;
                }
                juce::Path marker;
                const auto x = box.getCentreX(), d = juce::jlimit (4.f, 8.f, box.getWidth() / 7.f);
                marker.addTriangle (x - d, y - d * .5f, x + d, y - d * .5f, x, y + d * .5f);
                g.fillPath (marker);
                return;
            }
            if (locked)
            {
                g.setColour (COL_TEXT_SECONDARY);
                g.drawEllipse (11.f, y - 5.f, 10.f, 10.f, 1.1f);
                g.drawLine (12.5f, y + 3.5f, 19.5f, y - 3.5f, 1.1f);
            }
            const bool failure = ! locked && side == 1 && s.phase == Phase::unavailable;
            const bool hasIcon = side == 1 && row.icon.isValid() && ! failure && ! locked;
            const bool needsSource = side == 1 && row.needsAppPlayback();
            const auto pos = full && getHeight() >= 48 ? 23.f : 16.f;
            const auto radius = full ? juce::jmin (13.f, box.getHeight() * .23f) : 8.f;
            if (hasIcon && ! needsSource)
                g.drawImage (row.icon, juce::Rectangle<float> (pos - radius, y - radius, radius * 2, radius * 2));
            if (side == 1 && row.advancing() && ! locked && ! full)
            {
                g.setColour (COL_MUTED);
                g.drawEllipse (6.f, y - 10.f, 20.f, 20.f, 1.4f);
                juce::Path ring;
                ring.addCentredArc (16.f, y, 10.f, 10.f, 0.f, 0.f,
                    juce::MathConstants<float>::twoPi * float (s.matchPercent) / 100.f, true);
                g.setColour (hue);
                g.strokePath (ring, juce::PathStrokeType (1.7f));
            }
            if ((side == 0 && row.needPlayback()) || needsSource)
            {
                g.setColour (lit ? hue : COL_NORMAL);
                juce::Path play;
                play.addTriangle (pos - 4.f, y - 5.f, pos - 4.f, y + 5.f, pos + 4.f, y);
                g.fillPath (play);
            }
            const auto& caption = row.railText[static_cast<std::size_t> (side)];
            const bool dot = ! failure && ! locked && ! pick;
            if (! caption.detail.isEmpty())
                row.line (g, i18n::tr ("Match levels"), caption.detail, 13.f, COL_NORMAL, juce::Justification::centred);
            row.paintRailLine (g, caption.name, locked ? row.paintLockedReason (g, getLocalBounds(), caption.area) : caption.area, caption.warning ? (full ? 22 : 18) : row.nameFontHeight,
                               locked ? COL_TEXT_SECONDARY : lit || failure || pick ? hue : COL_NORMAL);
            if (dot)
            {
                const bool limited = side == 1 && row.protection.emphasize;
                const bool present = s.hostLive && ! s.awaitingAOutput && (side == 0 ? s.dawSignal : s.appSignal);
                g.setColour (limited ? COL_COPPER : present ? hue : COL_MUTED);
                const float r = full ? juce::jmin (4.5f, box.getHeight() * .09f) : 2.5f;
                g.fillEllipse (box.getRight() - (pos > 20.f ? 16.f : 11.5f) - r, y - r, r * 2, r * 2);
            }
        }
    private:
        AppEntry& row;
        int side;
    };
    #include "HyphaReferenceAppButtonText.h"
    Snapshot state;
    app_compare::AppProtectionHistory protectionHistory;
    app_compare::AppProtectionDisplay protection;
    bool audioSharingHint = false, appWaitingLong = false;
    app_compare::AppSilentInputHint appWaitHint;
   #if JUCE_WINDOWS
    app_compare::AppSilentInputHint silentInputHint;
   #endif
    presentation::Context presentationContext = presentation::defaultContext();
    bool hasDisplayed = false;
    i18n::Language displayLanguage = i18n::Language::english;
    juce::Image icon;
    Side daw { *this, "DAW", 0 }, app { *this, "APP", 1 }, more { *this, "Options", 2 };
    observatory::Button chooseApp { "Choose an app", false };
};
}
