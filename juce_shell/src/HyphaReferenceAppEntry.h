#pragma once

#include "HyphaLanguage.h"
#include "HyphaTextButton.h"
#include "HyphaTheme.h"
#include "app_compare/PostAppIcon.h"
#include "app_compare/PostHelperRefControl.h"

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
    std::function<void()> onLeave;
    ~AppEntry() override { if (onLeave && (active() || opening)) onLeave(); }
    void visibilityChanged() override
    {
        // A transient empty mailbox snapshot can hide this child for a single
        // refresh; it is not a request to leave REFERENCE.
        if (onLeave && isVisible() && ! isShowing() && (active() || opening)) onLeave();
    }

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

    void display (const Snapshot& snapshot)
    {
       #if defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET)
        // A test clock alone enables the route fixture, not the native icon service.
        if (snapshot.selectedPid != state.selectedPid || snapshot.generation != state.generation)
            icon = snapshot.selectedPid > 1 ? app_compare::postAppIcon (snapshot.selectedPid, 36) : juce::Image {};
       #endif
        state = snapshot;
        if (state.generation != 0) opening = false;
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
                case Reason::helperExited: return hypha::i18n::tr ("The helper app quit.");
                case Reason::deadline: return hypha::i18n::tr ("Comparison timed out.");
                case Reason::startFailure: return hypha::i18n::tr ("Comparison could not start.");
                case Reason::captureUnavailable: return hypha::i18n::tr ("Cannot get audio from the app.");
                case Reason::level: return hypha::i18n::tr ("Cannot safely match the levels.");
                case Reason::noSignal: return hypha::i18n::tr ("Play audio in both apps.");
                case Reason::owner: return hypha::i18n::tr ("Comparison was interrupted.");
                case Reason::none:
                case Reason::returned:
                case Reason::stopped: break;
            }
            if (state.phase == Phase::idle) return hypha::i18n::tr ("Choose an app to compare.");
            if (matching()) return hypha::i18n::tr ("Preparing comparison.");
            if (state.phase == Phase::opening || state.phase == Phase::choosing) return hypha::i18n::tr ("Select an app.");
            if (state.phase == Phase::recovering) return hypha::i18n::tr ("Ending comparison.");
            const auto name = displayableText (juce::String::fromUTF8 (state.selectedName.data(),
                                                               static_cast<int> (state.selectedName.size())).trim());
            return name.isNotEmpty() ? name : hypha::i18n::tr ("Listen to APP.");
        };
        app.setTooltip (explanation());
        app.setTitle (app.getTooltip());
        daw.setTitle (daw.getTooltip());
        repaint();
    }

    void resized() override
    {
        auto row = getLocalBounds().withSizeKeepingCentre (juce::jmin (220, getWidth()), getHeight()).reduced (0, 1);
        daw.setBounds (row.removeFromLeft ((row.getWidth() - 24) / 2));
        more.setBounds (row.removeFromRight (24));
        app.setBounds (row);
    }

private:
    bool active() const noexcept
    {
        return state.generation && state.phase != Phase::hidden && state.phase != Phase::idle
            && state.phase != Phase::unavailable && state.phase != Phase::recovering;
    }
    bool matching() const noexcept
    {
        return state.phase == Phase::matching && ! state.matchPaused && state.matchPercent < 100;
    }
    bool needPlayback() const noexcept
    {
        if (state.awaitingAOutput) return true;
        if (state.twoMix && matching() && ! state.dawSignal) return true;
        if (state.phase == Phase::recovering && ! state.aOutputConfirmed) return true;
        return state.twoMix && ! state.hostLive
            && ((state.phase == Phase::matching && ! state.matchPaused) || state.reason == Reason::deadline);
    }
    bool opening = false;
    void send (Action action)
    {
        if (action == Action::choose) opening = true;
        if (request) request (action);
    }
    void menu()
    {
        if (! active()) return;
        juce::PopupMenu items;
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
            const bool lit = side == 1 ? s.twoMix && s.hearingApp
                : side == 0 && ! s.hearingApp && s.hostLive && ! s.awaitingAOutput
                    && (s.phase != Phase::recovering || s.aOutputConfirmed);
            const auto box = getLocalBounds().toFloat().reduced (0.75f);
            const auto hue = side == 0 ? COL_FLORA_BR : COL_SPECTRUM_DELTA_BR;
            // A pale cyan on the warm near-black base otherwise lands on grey.
            // Retain the signal dot hue, and only intensify the lit APP fill.
            const bool appLit = lit && side == 1;
            const auto tint = appLit ? hue.withMultipliedSaturation (4.5f) : hue;
            g.setColour (BG.interpolatedWith (tint, pressed ? .26f : appLit ? .20f
                                                      : lit ? .16f : hover ? .09f : .035f));
            g.fillRoundedRectangle (box, 5.f);
            g.setColour (lit || hasKeyboardFocus (false) ? hue : COL_MUTED.withAlpha (.65f));
            g.drawRoundedRectangle (box, 5.f, 1.f);
            const auto y = box.getCentreY();
            if (side == 2)
            {
                g.setColour (isEnabled() ? COL_NORMAL : COL_MUTED);
                juce::Path marker;
                marker.addTriangle (8.f, y - 2.f, 16.f, y - 2.f, 12.f, y + 2.f);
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
            const bool ready = side == 1 && row.icon.isValid();
            const bool matching = side == 1 && row.matching();
            const bool needsSource = matching && ! locked && ! s.appSignal;
            if (ready && ! failure && ! locked && ! needsSource)
                g.drawImage (row.icon, juce::Rectangle<float> (8, y - 8, 16, 16));
            if (matching && ! locked)
            {
                g.setColour (COL_MUTED);
                g.drawEllipse (6.f, y - 10.f, 20.f, 20.f, 1.4f);
                juce::Path ring;
                ring.addCentredArc (16.f, y, 10.f, 10.f, 0.f, 0.f,
                    juce::MathConstants<float>::twoPi * float (s.matchPercent) / 100.f, true);
                g.setColour (hue);
                g.strokePath (ring, juce::PathStrokeType (1.7f));
            }
            g.setColour (locked ? COL_TEXT_SECONDARY : lit || failure ? hue : COL_NORMAL);
            if ((side == 0 && row.needPlayback()) || needsSource)
            {
                juce::Path play;
                play.addTriangle (12.f, y - 5.f, 12.f, y + 5.f, 20.f, y);
                g.fillPath (play);
            }
            const juce::String text = side == 0 ? "DAW" : failure ? "!" :
                s.phase == Phase::idle && ! locked ? "+" : "APP";
            const auto area = getLocalBounds().withTrimmedLeft (20).withTrimmedRight (12);
            g.setFont (displayTextFont (text, presentation::defaultContext(), typography::TextRole::body,
                                        typography::Composition::information, area.toFloat()).withHeight (text.length() == 1 ? 18.f : 13.f));
            g.drawText (text, area, juce::Justification::centred, false);
            if (! failure && ! locked)
            {
                g.setColour ((side == 0 ? s.dawSignal : s.appSignal) ? hue : COL_MUTED);
                g.fillEllipse (box.getRight() - 14.f, y - 2.5f, 5.f, 5.f);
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
