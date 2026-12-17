#pragma once
#include "HyphaKirinPopupMenu.h"
#include "HyphaLanguage.h"
#include "HyphaTextButton.h"
#include "HyphaTheme.h"
#include "app_compare/AppCompareOsSupport.h"
#include "app_compare/PostAppIcon.h"
#include "app_compare/PostHelperRefControl.h"
#include <algorithm>
namespace hypha::reference_ui
{
class AppEntry final : public juce::Component
{
public:
    using Phase = app_compare::PostAppSnapshot::Phase;
    using Reason = app_compare::PostHelperLifecycle::Reason;
    using Action = app_compare::PostAppAction;
    using Snapshot = app_compare::PostAppSnapshot;
    std::function<void (Action)> request;
    AppEntry()
    {
        setComponentID ("reference-app-entry");
        daw.setComponentID ("reference-app-daw");
        app.setComponentID ("reference-app-app");
        more.setComponentID ("reference-app-options");
        addAndMakeVisible (daw);
        addAndMakeVisible (app);
        addAndMakeVisible (more);
        daw.onClick = [this] { if (state.hearingApp || matching()) send (Action::listenA); };
        app.onClick = [this] {
            if (! state.twoMix) return;
            if (state.phase == Phase::idle || state.phase == Phase::unavailable) send (Action::choose);
            else if (state.phase == Phase::ready) send (Action::start);
            else if (state.matchPaused || (! state.hearingApp && state.matchPercent == 100)) send (Action::listenApp);
        };
        more.onClick = [this] { menu(); };
    }
private:
    // The chosen app's own name, shown on the APP side and ticked in the menu (owner 12-15:
    // "どのAPPが選択されているのか分かる表示が必要").
    juce::String selectedAppName() const
    {
        const auto* first = state.selectedName.data();
        const auto length = std::find (first, first + state.selectedName.size(), '\0') - first;
        return displayableText (juce::String::fromUTF8 (first, static_cast<int> (length)).trim());
    }
public:
    void display (const Snapshot& snapshot)
    {
       #if defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET)
        // A test clock alone enables the route fixture, not the native icon service.
        if (snapshot.selectedPid != state.selectedPid || snapshot.generation != state.generation)
            icon = snapshot.selectedPid > 1 ? app_compare::postAppIcon (snapshot.selectedPid, 36) : juce::Image {};
       #endif
        state = snapshot;
        const bool complete = state.matchPercent == 100 && state.generation != 0;
        daw.setEnabled ((complete && state.hearingApp) || matching());
        app.setEnabled (state.twoMix && (state.phase == Phase::idle || state.phase == Phase::unavailable
                        || state.phase == Phase::ready || state.matchPaused || (complete && ! state.hearingApp)));
        more.setEnabled (active());
        daw.setTooltip (hypha::i18n::tr (needPlayback() ? "Start DAW playback." : "Listen to DAW."));
        more.setTooltip (hypha::i18n::tr ("Comparison options"));
        more.setTitle (more.getTooltip());
        const auto explanation = [&] {
            if (! state.twoMix) return hypha::i18n::tr ("Compare whole songs with APP. Use POST in 2MIX.");
            switch (snapshot.reason)
            {
                case Reason::permission: return hypha::i18n::tr ("Audio capture is not allowed.");
                case Reason::protectedAudio: return hypha::i18n::tr ("Protected audio cannot be compared.");
                case Reason::closed: return hypha::i18n::tr ("The selected app closed.");
                case Reason::helperExited: return app_compare::appCaptureOsSupported() ? hypha::i18n::tr ("The helper app quit.") : app_compare::appCaptureOsReason();
                case Reason::deadline: return app_compare::appCaptureOsSupported() ? hypha::i18n::tr ("Comparison timed out.") : app_compare::appCaptureOsReason();
                case Reason::startFailure: return app_compare::appCaptureOsSupported() ? hypha::i18n::tr ("Comparison could not start.") : app_compare::appCaptureOsReason();
                case Reason::captureUnavailable: return app_compare::appCaptureOsSupported() ? hypha::i18n::tr ("Cannot get audio from the app.") : app_compare::appCaptureOsReason();
                case Reason::level: return hypha::i18n::tr ("Cannot safely match the levels.");
                case Reason::noSignal: return hypha::i18n::tr ("No audio source is available. Play the app on this computer and try again.");
                case Reason::owner: return hypha::i18n::tr ("Comparison was interrupted.");
                case Reason::none: case Reason::returned: case Reason::stopped: break;
            }
            if (state.phase == Phase::idle) return hypha::i18n::tr ("Choose an app to compare.");
            const auto current = selectedAppName();
            // Waiting is not a permission error, a timed-out capture or proof
            // of another device playing. Keep listening-time hints separate.
            if (matching() && state.hostLive && state.selectedPid > 1 && ! state.appSignal && state.appTicks != 100)
                return current.isNotEmpty() ? hypha::i18n::tr ("Check that %1 is playing on this computer.").replace ("%1", current)
                    : hypha::i18n::tr ("No audio from the selected app. Check whether it is playing here or on another device.");
            if (matching() && ! state.dawSignal && state.appSignal && state.dawTicks != 100)
                return hypha::i18n::tr ("Start DAW playback.");
            if (needsAppPlayback()) return current.isNotEmpty() ? hypha::i18n::tr ("Play in %1").replace ("%1", current)
                : hypha::i18n::tr ("Start playback in the selected app.");
            if (matching()) return hypha::i18n::tr ("Preparing comparison.");
            if (state.phase == Phase::opening || state.phase == Phase::choosing) return hypha::i18n::tr ("Select an app.");
            if (state.phase == Phase::recovering) return hypha::i18n::tr ("Ending comparison.");
            const auto& name = current;
            return name.isNotEmpty() ? name : hypha::i18n::tr ("Listen to APP.");
        };
        app.setTooltip (explanation());
        app.setTitle (app.getTooltip());
        daw.setTitle (daw.getTooltip());
        repaint();
    }
    // A single geometry boundary for the editor and offscreen renderer. An active
    // Reference return control must not be covered, even by an APP explanation.
    juce::Rectangle<int> layoutIn (juce::Rectangle<int> body, const Snapshot& snapshot,
                                  bool keepReference, bool access, bool returnControl)
    {
        const bool shown = snapshot.phase != Phase::hidden && body.getWidth() >= 248 && body.getHeight() >= 28;
        setVisible (shown);
        if (! shown) return body;
        const auto height = controls (body.getWidth()).height;
        const bool idle = snapshot.phase == Phase::idle;
        const bool takeBody = snapshot.twoMix && ! returnControl && (! idle || (! keepReference && ! access));
        const int message = idle && access && snapshot.twoMix && ! keepReference ? (body.getWidth() > 500 ? 42 : 22) : 0;
        const int rail = juce::jmin (body.getHeight(), height + 4 + message);
        setBounds (takeBody ? body : body.removeFromBottom (rail));
        display (snapshot);
        return takeBody ? juce::Rectangle<int>{} : body;
    }
    void resized() override
    {
        const auto d = controls (getWidth());
        const auto h = juce::jmin (d.height, juce::jmax (0, getHeight() - 2));
        const int pad = juce::jmin (getHeight() > h + 42 ? d.pad : 1, juce::jmax (0, getHeight() - h));
        const auto w = juce::jlimit (0, d.width, (getWidth() - d.more - 2 * d.gap) / 2);
        const int x = (getWidth() - 2 * (w + d.gap) - d.more) / 2, y = getHeight() - h - pad;
        daw.setBounds (x, y, w, h);
        app.setBounds (x + w + d.gap, y, w, h);
        more.setBounds (x + 2 * (w + d.gap), y, d.more, h);
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (BG);
        auto area = getLocalBounds().withBottom (daw.getY()).reduced (3, 1);
        if (! state.twoMix || area.getHeight() < 16) return;
        auto name = selectedAppName();
        if (name.isEmpty()) name = "APP";
        const bool wide = getWidth() >= 520;
        const bool large = getWidth() >= 720;
        const auto heading = large ? 32.f : wide ? 23.f : getWidth() >= 360 ? 17.f : 14.f;
        const auto label = large ? 19.f : wide ? 16.f : 12.f;
        const auto grey = COL_MUTED.interpolatedWith (COL_NORMAL, .72f);
        const auto ice = COL_SPECTRUM_DELTA_BR;
        const auto tr = [] (const char* key) { return hypha::i18n::tr (key); };
        // Keep the action visible even if the source name is unusually long.
        // The first row and the menu retain the original display label.
        const auto named = [&] (const char* key, bool headline = false) {
            const auto pattern = tr (key);
            auto text = pattern.replace ("%1", name);
            if (! headline) return text;
            const auto font = labelFont (displayTextFont (text, presentation::defaultContext(), typography::TextRole::body,
                                               typography::Composition::information, area.toFloat()), heading);
            const auto usable = juce::jmin (area.getWidth(), more.getRight() - daw.getX());
            if (font.getStringWidth (text) <= usable) return text;
            text = pattern.replace ("%1", "APP");
            int first = 1, last = name.length() - 1;
            while (first <= last)
            {
                const auto n = first + (last - first) / 2;
                const auto shortName = name.substring (0, n).trimEnd() + juce::String::fromUTF8 ("…");
                const auto candidate = pattern.replace ("%1", shortName);
                if (font.getStringWidth (candidate) <= usable) { text = candidate; first = n + 1; }
                else last = n - 1;
            }
            return text;
        };
        const auto centre = juce::Justification::centred;
        const auto message = [&] (const juce::String& text) {
            line (g, text, area, juce::jmin (heading, float (area.getHeight()) - 2.f), COL_NORMAL, centre);
        };
        if (state.phase == Phase::idle) return message (tr ("Compare with an app: press APP to choose"));
        if (state.phase == Phase::unavailable)
        {
            // Retiring a route clears its choice. Never suggest that a previous
            // name, playback position or level can be used to resume it.
            const auto why = state.reason;
            if (! app_compare::appCaptureOsSupported() || (why != Reason::closed && why != Reason::captureUnavailable
                && why != Reason::helperExited && why != Reason::startFailure && why != Reason::owner)) return message (app.getTooltip());
            const auto step = tr (why == Reason::closed ? "Reopen the app and choose it with !." : "Press ! to choose the app again.");
            if (area.getHeight() < int (heading + label + 4.f)) return message (step);
            auto block = area.withSizeKeepingCentre (area.getWidth(), int (heading + label + (wide ? 24 : 6)));
            line (g, app.getTooltip(), block.removeFromTop (int (heading + 2.f)), heading, COL_NORMAL, centre);
            line (g, step, block, label, COL_FLORA_BR, centre);
            return;
        }
        if (state.phase == Phase::recovering) return message (tr (state.awaitingAOutput ? "Waiting for DAW output" : "Ending comparison."));
        if (! active() || state.phase == Phase::opening || state.phase == Phase::choosing || state.selectedPid <= 1)
            return message (tr ("Choose an app to start"));
        const bool live = state.hostLive && ! state.awaitingAOutput;
        const bool signal = live && state.appSignal, dawInput = live && state.dawSignal;
        const bool ready = state.matchPercent == 100;
        const bool heard = listening();
        const bool dawSide = live && state.phase == Phase::listening && ready && ! state.hearingApp;
        const bool limited = heard && state.monitorLimited;
        const bool advancing = matching() && signal && dawInput;
        const bool appDone = live && matching() && state.appTicks == 100;
        const bool dawDone = live && matching() && state.dawTicks == 100;
        const auto playApp = named ("Play in %1", true), playDaw = tr ("Play the DAW");
        juce::String title, detail, level;
        if (state.awaitingAOutput) title = level = tr ("Waiting for DAW output");
        else if (! live)
        {
            title = matching() ? named ("Play the DAW and %1", true) : playDaw;
            if (matching()) detail = tr ("Play both together: about 10 seconds. Output: DAW.");
            level = tr ("Waiting for input");
        }
        else if (state.matchPaused)
        {
            title = tr ("DAW selected"); detail = named ("Press %1 to restart matching"); level = tr ("Match paused");
        }
        else if (heard)
        {
            title = named ("Listening to %1", true);
            detail = limited ? named ("%1 output is limited for safety. Levels may differ.")
                             : tr ("Switch to the DAW with the DAW button.");
            level = tr (limited ? "Output limited" : "Matched");
        }
        else if (dawSide)
        {
            title = dawInput ? tr ("DAW selected") : playDaw;
            detail = signal ? named ("Press %1 to switch to it.") : playApp;
            level = tr ("Matched");
        }
        else if (ready)
        {
            title = signal ? named ("Checking %1 output", true) : playApp;
            if (! signal) detail = tr ("Your level match is still available.");
            level = tr ("Matched");
        }
        else if (matching())
        {
            const bool needApp = ! signal && ! appDone, needDaw = ! dawInput && ! dawDone;
            if (needApp && needDaw) title = named ("Play the DAW and %1", true);
            else if (needApp || needDaw) title = needApp ? playApp : playDaw;
            else if (appDone && dawDone) title = named ("Checking %1 and DAW", true);
            else title = named (state.matchPercent ? (wide ? "Matching %1 and DAW" : "%1 and DAW: matching")
                                                    : (wide ? "Receiving %1 and DAW" : "%1 and DAW: received"), true);
            detail = tr (needApp && needDaw ? "Play both together: about 10 seconds. Output: DAW."
                                             : "Output while matching: DAW");
            level = advancing ? tr ("Matching %1%").replace ("%1", juce::String (int (state.matchPercent)))
                              : tr (needApp || needDaw ? "Waiting for input" : "Matching");
        }
        else title = level = tr ("Preparing comparison.");
        using VolumeNote = Snapshot::DirectVolume; const bool handedOff = live && state.generation && state.directVolume != VolumeNote::none;
        const bool deficit = ! handedOff && live && ready && state.generation && ! state.matchPaused && state.matchShortfallDb > 0.5f;
        if (deficit) level = tr ("Matched (app %1 dB quieter)").replace ("%1", juce::String (state.matchShortfallDb, 1));
        const bool peak = ! handedOff && heard && state.peakShortfallDb > 0.5f;
        if (peak) {
            if (deficit) (wide ? detail : title) = level; // compact has no second heading line
            level = tr ("Loud parts %1 dB quieter").replace ("%1", juce::String (state.peakShortfallDb, 1));
        }
        if (handedOff) {
            title = tr (heard && state.directVolume == VolumeNote::confirmed ? "App sound is also playing directly" : "App volume changed");
            detail.clear();
            level = tr ("Reselect to rematch");
        }
        const int headRoom = detail.isNotEmpty() && matching() ? 30 : 24;
        const auto rowH = juce::jlimit (15, large ? 50 : wide ? 34 : 24, (area.getHeight() - headRoom) / 4);
        if (area.getHeight() < 4 * rowH + 16) return message (title);
        const auto width = juce::jmin (area.getWidth(), more.getRight() - daw.getX());
        area = area.withSizeKeepingCentre (width, area.getHeight());
        area.removeFromBottom (juce::jlimit (0, large ? 19 : wide ? 11 : 3, area.getHeight() - 4 * rowH - headRoom));
        auto steps = area.removeFromBottom (4 * rowH);
        const auto tint = heard ? ice : dawSide || state.matchPaused ? COL_FLORA_BR : COL_NORMAL;
        if (detail.isNotEmpty() && area.getHeight() >= int (heading + label + 2.f))
        {
            const int gap = wide ? 12 : 0;
            auto lines = area.withSizeKeepingCentre (width, juce::jmin (area.getHeight(), int (heading + label) + gap + 6));
            line (g, title, lines.removeFromTop (int (heading + 2.f)), heading, tint, centre);
            lines.removeFromTop (gap);
            line (g, detail, lines, label, matching() ? COL_FLORA_BR : grey, centre);
        }
        else line (g, title, area, juce::jmin (heading, float (area.getHeight() - 1)), tint, centre);
        const auto step = [&] (const juce::String& caption, const juce::String& value,
                               bool done, bool focus, bool caution, bool progressing = false) {
            auto row = steps.removeFromTop (rowH);
            const auto accent = caution ? COL_COPPER : COL_SPECTRUM_DELTA;
            g.setColour (focus ? BG.interpolatedWith (accent, .09f) : BG);
            g.fillRoundedRectangle (row.toFloat(), 4.f);
            g.setColour (COL_MUTED.withAlpha (.45f)); g.fillRect (row.removeFromTop (1));
            auto pairs = row.reduced (wide ? 10 : 2, 0);
            const bool amount = (deficit || peak || handedOff) && value == level;
            const auto split = amount ? (large ? 245 : wide ? 174 : 88) : large ? 300 : wide ? 214 : pairs.getWidth() / 2;
            auto left = pairs.removeFromLeft (value.length() <= 8 ? pairs.getWidth() - (wide ? 180 : 104) : split);
            auto iconArea = left.removeFromLeft (large ? 40 : wide ? 32 : 20);
            const auto c = iconArea.getCentre().toFloat();
            const float r = float (juce::jmin (rowH, iconArea.getWidth())) * .29f;
            g.setColour (done || focus || progressing ? accent : COL_MUTED);
            if (done)
            {
                juce::Path tick;
                tick.startNewSubPath (c.x - r * .7f, c.y); tick.lineTo (c.x - r * .15f, c.y + r * .5f);
                tick.lineTo (c.x + r * .8f, c.y - r * .5f);
                g.strokePath (tick, juce::PathStrokeType (wide ? 2.1f : 1.5f));
            }
            else
            {
                g.drawEllipse (c.x - r, c.y - r, r * 2, r * 2, 1.f);
                if (focus || progressing) g.fillEllipse (c.x - r * .5f, c.y - r * .5f, r, r);
            }
            line (g, caption, left, label, focus ? ice : grey, juce::Justification::centredLeft);
            line (g, value, pairs, amount && ! wide ? 11.f : label, done || focus || progressing ? COL_NORMAL : grey,
                  juce::Justification::centredRight);
        };
        const auto input = [&] (bool present, bool appSide) {
            if (! live) return tr ("Input unconfirmed");
            const int ticks = appSide ? state.appTicks : state.dawTicks;
            if (matching() && ticks > 0 && ticks <= 100)
                return tr (present ? "Received" : "Collected") + "  " + juce::String (ticks) + "%";
            if (present) return tr ("Received");
            if (ready && appSide)
                return wide ? named ("Not yet: play in %1") : tr ("Not yet");
            if (matching() || (ready && dawSide))
                return wide ? (appSide ? playApp : playDaw) : tr ("Not yet");
            return tr ("No input");
        };
        step (tr ("Selected app"), name, true, false, false);
        // Receiving audio is not finishing the side's 100 accepted intervals.
        step (named ("%1 audio"), input (signal, true), appDone || (ready && signal && state.appTicks == 100),
              ! appDone && ! signal && live && ! dawSide && ! state.matchPaused, false,
              matching() && signal && ! appDone);
        step (tr ("DAW audio"), input (dawInput, false), dawDone || (ready && dawInput && state.dawTicks == 100),
              ! dawDone && ! dawInput && (matching() || ! live || dawSide), false,
              matching() && dawInput && ! dawDone);
        const bool caution = limited || peak || handedOff;
        step (tr ("Level match"), level, ready && live && ! caution,
              caution || (matching() && live && (dawInput || dawDone) && (signal || appDone)), caution);
    }
private:
    struct Dimensions { int width, height, more, gap, pad; float text; };
    static Dimensions controls (int width) noexcept
    {
        if (width >= 740) return {326, 66, 66, 10, 16, 21.f};
        if (width >= 500) return {256, 50, 52, 8, 8, 18.f};
        if (width >= 390) return {182, 40, 46, 6, 4, 16.f};
        if (width >= 335) return {155, 38, 38, 5, 3, 14.f};
        return {124, 32, 34, 4, 2, 13.f};
    }
    static void line (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> box,
                      float size, juce::Colour hue, juce::Justification where)
    {
        if (box.isEmpty() || text.isEmpty()) return;
        g.setFont (labelFont (displayTextFont (text, presentation::defaultContext(), typography::TextRole::body,
                                    typography::Composition::information, box.toFloat()), size));
        g.setColour (hue);
        text_style::drawText (g, text, box.toFloat(), where, true, text_style::LabelPolicy::fixed);
    }
    bool listening() const noexcept
    {
        return state.twoMix && state.phase == Phase::listening && state.generation && state.hostLive
            && state.hearingApp && state.appSignal && ! state.awaitingAOutput && state.matchPercent == 100;
    }
    bool active() const noexcept
    {
        return state.generation && state.phase != Phase::hidden && state.phase != Phase::idle
            && state.phase != Phase::unavailable && state.phase != Phase::recovering;
    }
    bool matching() const noexcept
    {
        return state.phase == Phase::matching && ! state.matchPaused && state.matchPercent < 100;
    }
    bool needsAppPlayback() const noexcept
    {
        return state.twoMix && ! state.appSignal && ((matching() && state.appTicks != 100)
            || (state.phase == Phase::listening && state.hearingApp)
            || (state.phase == Phase::matching && state.matchPercent == 100 && state.generation
                && state.selectedPid > 1 && state.hostLive && ! state.awaitingAOutput));
    }
    bool needPlayback() const noexcept
    {
        if (state.awaitingAOutput) return true;
        if (state.twoMix && matching() && ! state.dawSignal && state.dawTicks != 100) return true;
        if (state.phase == Phase::recovering && ! state.aOutputConfirmed) return true;
        return state.twoMix && ! state.hostLive
            && ((state.phase == Phase::matching && ! state.matchPaused) || state.reason == Reason::deadline);
    }
    void send (Action action)
    {
        if (request) request (action);
    }
    void menu()
    {
        if (! active()) return;
        juce::PopupMenu items;
        // The default look draws Japanese as boxes on Windows (12-15 photo); use the shared menu font.
        items.setLookAndFeel (&kirin_popup::appearance());
        if (const auto chosen = selectedAppName(); chosen.isNotEmpty())
        {
            items.addItem (3, chosen, false, true);
            items.addSeparator();
        }
        items.addItem (1, hypha::i18n::tr ("Choose another app"), state.twoMix);
        items.addItem (2, hypha::i18n::tr ("End comparison"));
        const auto owner = juce::Component::SafePointer<AppEntry> (this);
        items.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&more),
            [owner, generation = state.generation] (int item) {
                if (! owner || ! owner->active() || owner->state.generation != generation) return;
                if (item == 1 && owner->state.twoMix) owner->send (Action::change);
                if (item == 2) owner->send (Action::stop);
            });
    }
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
                side == 0 && ! s.hearingApp && s.hostLive && ! s.awaitingAOutput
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
            g.setColour (lit || pick || hasKeyboardFocus (false) ? hue : COL_MUTED.withAlpha (.65f));
            g.drawRoundedRectangle (box, 5.f, 1.f);
            const auto y = box.getCentreY();
            if (side == 2)
            {
                g.setColour (isEnabled() ? COL_NORMAL : COL_MUTED);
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
            if (side == 1 && row.matching() && ! locked && s.hostLive && s.dawSignal && s.appSignal && ! full)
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
            const auto chosen = side == 1 ? row.selectedAppName() : juce::String();
            const auto text = side == 0 ? juce::String ("DAW") : failure ? "!" : pick
                ? i18n::tr (getWidth() >= 182 ? "APP   Choose an app" : "Choose APP")
                : chosen.isNotEmpty() ? chosen : juce::String ("APP");
            const bool dot = ! failure && ! locked && ! pick;
            const auto left = hasIcon || locked || needsSource || (side == 0 && row.needPlayback())
                ? int (pos + radius + 4.f) : pick ? 3 : 7;
            const auto right = dot ? (pos > 20.f ? 24 : 20) : 3;
            const auto area = getLocalBounds().withTrimmedLeft (left).withTrimmedRight (right);
            const auto sz = full ? controls (row.getWidth()).text : 13.f;
            const auto font = labelFont (displayTextFont (text, presentation::defaultContext(), typography::TextRole::body,
                                               typography::Composition::information, area.toFloat()), sz);
            const bool abbrev = side == 1 && ! failure && ! locked && ! pick
                && font.getStringWidth (text) > area.getWidth();
            line (g, abbrev ? juce::String ("APP") : text, area, failure ? (full ? 22.f : 18.f) : sz,
                  locked ? COL_TEXT_SECONDARY : lit || failure || pick ? hue : COL_NORMAL, juce::Justification::centred);
            if (dot)
            {
                const bool limited = side == 1 && row.listening() && s.monitorLimited;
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
    Snapshot state;
    juce::Image icon;
    Side daw { *this, "DAW", 0 }, app { *this, "APP", 1 }, more { *this, "Options", 2 };
};
}
