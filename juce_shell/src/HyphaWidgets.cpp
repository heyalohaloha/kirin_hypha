#include "HyphaNameTextEditor.h"
#include "HyphaWidgets.h"
#include "HyphaPairLabels.h"
#include "HyphaKeyLight.h"

#include "BinaryData.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTextStyle.h"

namespace hypha
{
    namespace
    {
        int pairBadgeInset (const presentation::Context& context) noexcept
        {
            return juce::jlimit (2, 6, juce::roundToInt (context.logicalWidth / 150.0f));
        }

        // Allowed name characters: ASCII graphic + space (parity with the FFI's sanitize_name
        // contract / the prior POST field). The FFI sanitizes its own copy regardless.
        juce::String allowedNameChars()
        {
            juce::String s;
            for (int c = 0x20; c <= 0x7E; ++c)
                s += (juce::juce_wchar) c;
            return s;
        }
    }

    // ── deriveLedState (led.rs priority hierarchy) ─────────────────────────────────────────
    LedState deriveLedState (bool measureAlive, int signalState,
                             bool recording, bool recordAcknowledged, bool presetAvailable)
    {
        const bool active = (signalState == 1); // C ABI: 1 = Active
        if (! measureAlive)
            return LedState::Error;
        if (recording) // recording is a complete block (led.rs:49-60) — never falls through
        {
            if (! recordAcknowledged) return LedState::RecordStandby;        // waiting for PRE ack
            if (active)               return LedState::RecordActive;         // ack + Active -> pulse
            return LedState::RecordReady;                                    // ack but signal stopped
        }
        if (presetAvailable && active) return LedState::PresetAvailable;
        if (active)                    return LedState::WatchBreathing;
        return LedState::Idle;
    }

    // ── StatusLed ──────────────────────────────────────────────────────────────────────────
    StatusLed::StatusLed()
    {
        setInterceptsMouseClicks (true, false);
        setTooltip ("No active signal.");
    }

    void StatusLed::setState (LedState s)
    {
        if (s != state)
        {
            state = s;
            switch (state)
            {
                case LedState::Idle:            setTooltip ("No active signal."); break;
                case LedState::Error:           setTooltip ("Measurement stopped. Reload Hypha"); break;
                case LedState::RecordStandby:   setTooltip ("Waiting for the recording pair."); break;
                case LedState::RecordReady:     setTooltip ("Ready to record"); break;
                case LedState::WatchBreathing:  setTooltip ("Measurement is active."); break;
                case LedState::RecordActive:    setTooltip ("Recording is active."); break;
                case LedState::PresetAvailable: setTooltip ("A saved result is available."); break;
            }
            repaint();
        }
    }

    void StatusLed::paint (juce::Graphics& g)
    {
        juce::Colour c;
        switch (state)
        {
            case LedState::Idle:            c = COL_LED_GREY; break;
            case LedState::Error:           c = COL_LED_YELLOW; break;
            case LedState::RecordStandby:
            case LedState::RecordReady:     c = dim (COL_LED_GREEN, 0.45f); break;
            case LedState::WatchBreathing:  c = COL_LED_BLUE; break;
            case LedState::RecordActive:    c = COL_LED_GREEN; break;
            case LedState::PresetAvailable: c = COL_FLORA; break;
        }

        g.setColour (c);
        const auto b = getLocalBounds().toFloat();
        // Radius 5 (led.rs), but never past the bounds: a circle clipped by a 7 px slot reads as a square.
        const auto diameter = juce::jmin (10.0f, b.getWidth(), b.getHeight());
        g.fillEllipse (b.withSizeKeepingCentre (diameter, diameter));
    }

    // ── PairDropdownButton ───────────────────────────────────────────────────────────────
    PairDropdownButton::PairDropdownButton()
        : juce::TextButton ("Pair menu")
    {
        setWantsKeyboardFocus (true);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void PairDropdownButton::paintButton (
        juce::Graphics& g, bool highlighted, bool down)
    {
        const key_light::Scope light (*this);
        const auto bounds = getLocalBounds().toFloat();
        surface_material::paintControl (
            g, bounds.reduced (0.5f), highlighted, down, getToggleState(), COL_FLORA_BR);
        const float centreX = bounds.getCentreX();
        const float centreY = bounds.getCentreY() + (down ? 1.0f : 0.0f);
        constexpr float halfWidth = 4.0f;
        constexpr float halfHeight = 2.5f;
        juce::Path arrow;
        arrow.addTriangle (centreX - halfWidth, centreY - halfHeight,
                           centreX + halfWidth, centreY - halfHeight,
                           centreX, centreY + halfHeight);
        g.setColour (isEnabled()
                         ? findColour (getToggleState()
                                           ? juce::TextButton::textColourOnId
                                           : juce::TextButton::textColourOffId,
                                       true)
                         : COL_MUTED);
        g.fillPath (arrow);
    }

    // ── MyceliumBackground ───────────────────────────────────────────────────────────────
    MyceliumBackground::MyceliumBackground()
    {
        image = juce::ImageFileFormat::loadFrom (BinaryData::bg_mycelium_png,
                                                 (size_t) BinaryData::bg_mycelium_pngSize);
    }

    void MyceliumBackground::draw (juce::Graphics& g, juce::Rectangle<int> area) const
    {
        g.setColour (BG);
        g.fillRect (area); // fallback / behind a non-opaque image
        if (image.isValid())
        {
            // Opaque, stretched to fill (300×200 asset == window, so 1:1). LINEAR by default.
            g.drawImage (image, area.toFloat(), juce::RectanglePlacement::stretchToFit);
        }
    }

    // ── EditableName ─────────────────────────────────────────────────────────────────────
    EditableName::EditableName()
    {
        setWantsKeyboardFocus (true);
        setTitle ("PRE name");
        setDescription ("Press Return to edit the PRE name");

        editor = std::make_unique<NameTextEditor>();
        editor->setWantsKeyboardFocus (true);
        editor->setMultiLine (false);
        editor->setReturnKeyStartsNewLine (false);
        editor->setInputRestrictions (16, allowedNameChars()); // parity with sanitize_name (≤16)
        // A name may be typed in Japanese; the native font carries every script while editing.
        editor->setFont (nativeTextFont (presentationContext, typography::TextRole::selector));
        editor->setColour (juce::TextEditor::backgroundColourId, kFieldFill);
        editor->setColour (juce::TextEditor::textColourId, COL_FLORA);
        editor->setColour (juce::TextEditor::outlineColourId, COL_MUTED);
        editor->setColour (juce::TextEditor::focusedOutlineColourId, COL_FLORA);
        editor->setColour (juce::CaretComponent::caretColourId, COL_FLORA);
        editor->onReturnKey = [this] { commitEditing(); };
        editor->onEscapeKey = [this] { cancelEditing(); };
        editor->onFocusLost = [this] { cancelEditing(); }; // egui: only lost_focus+Enter commits
        addChildComponent (*editor); // hidden until editing
    }

    void EditableName::setModelName (const juce::String& raw)
    {
        rawName = raw;
        refreshTooltip();
        if (! editing)
            repaint();
    }

    void EditableName::setDisplayName (const juce::String& observed, const juce::String& detail)
    {
        if (displayName == observed && displayDetail == detail) return;
        displayName = observed;
        displayDetail = detail;
        refreshTooltip();
        if (! editing) repaint();
    }

    void EditableName::refreshTooltip()
    {
        const auto heading = displayName.isEmpty() ? rawName : displayName;
        const auto value = heading.isEmpty() ? fallback : heading;
        const auto detail = displayDetail.isNotEmpty() ? displayDetail
                            : onSelect ? (heading.isNotEmpty() ? pair_labels::pairedLabel (heading) : juce::String())
                                     : (value.isNotEmpty() ? prefix + value : juce::String());
        setTooltip ((editingEnabled ? enabledTooltip : lockedTooltip)
                    + (detail.isNotEmpty() ? "\n" + detail : juce::String()));
    }

    void EditableName::setEditingEnabled (bool enabled)
    {
        if (enabled == editingEnabled)
            return;
        editingEnabled = enabled;
        if (! enabled && editing)
            cancelEditing();
        refreshTooltip();
    }

    void EditableName::startEditing()
    {
        if (! editingEnabled || editing)
            return;
        editing = true;
        editor->setText (rawName, juce::dontSendNotification); // edit the RAW name (not display/fallback)
        editor->setBounds (getLocalBounds());
        editor->setVisible (true);
        editor->toFront (false);
        editor->grabKeyboardFocus();
        editor->selectAll();
        repaint();
    }

    void EditableName::commitEditing()
    {
        if (! editing)
            return;
        editing = false;
        const juce::String txt = editor->getText();
        editor->setVisible (false);
        rawName = txt; // optimistic; FFI sanitizes its own copy (ASCII graphic+space ≤16 passes unchanged)
        if (onCommit)
            onCommit (txt);
        repaint();
    }

    void EditableName::cancelEditing()
    {
        if (! editing)
            return;
        editing = false;
        editor->setVisible (false); // discard the buffer (no commit)
        repaint();
    }

    void EditableName::activate()
    {
        // Locked: the click says why (onLocked) and never selects or edits.
        if (! editingEnabled) { if (onLocked && isEnabled()) onLocked(); return; }
        if (! isEnabled()) return;
        if (onSelect) onSelect();
        else if (! editing) startEditing();
    }

    std::unique_ptr<juce::AccessibilityHandler> EditableName::createAccessibilityHandler()
    {
        class Handler final : public juce::AccessibilityHandler
        {
        public:
            Handler (juce::Component& name, juce::AccessibilityActions actions)
                : AccessibilityHandler (name, juce::AccessibilityRole::button, std::move (actions)) {}
            juce::String getTitle() const override
            { return text_style::shownText (getComponent().getTitle()); }
            juce::String getDescription() const override
            { return text_style::shownText (getComponent().getDescription()); }
        };
        return std::make_unique<Handler> (*this,
            juce::AccessibilityActions().addAction (juce::AccessibilityActionType::press,
                                                    [this] { activate(); }));
    }

    void EditableName::mouseDown (const juce::MouseEvent& event)
    {
        if (onSelect && event.getNumberOfClicks() > 1) return;
        activate();
    }

    bool EditableName::setSelectionPreview (const juce::String& text, std::uint64_t generation)
    {
        const auto fits = text.isNotEmpty()
            && text_style::shownWidth (monoFont (presentationContext, typography::TextRole::selector), text)
                + 2 * (onSelect && rawName.isEmpty() ? pairBadgeInset (presentationContext) : 2) <= getWidth();
        const auto next = fits ? text : juce::String();
        const auto nextGeneration = fits ? generation : 0;
        if (selectionPreview != next || previewGeneration != nextGeneration)
        {
            selectionPreview = next; previewGeneration = nextGeneration; repaint();
        }
        return fits;
    }

    void EditableName::resized()
    {
        paintedPreview = 0;
        if (editing)
            editor->setBounds (getLocalBounds());
    }

    void EditableName::paint (juce::Graphics& g)
    {
        if (editing)
            return; // the TextEditor child paints itself

        const auto heading = displayName.isEmpty() ? rawName : displayName;
        const bool empty = heading.isEmpty();
        const bool previewFits = selectionPreview.isNotEmpty()
            && text_style::shownWidth (monoFont (presentationContext, typography::TextRole::selector), selectionPreview)
                + 2 * (empty && onSelect ? pairBadgeInset (presentationContext) : 2) <= getWidth();
        const bool chooseFits = empty && onSelect && editingEnabled
            && text_style::shownWidth (monoFont (presentationContext, typography::TextRole::selector), pair_labels::choose)
                + 2 * pairBadgeInset (presentationContext) <= getWidth();
        // A narrow badge gives the room between PRE and the name to the name.
        auto paired = pair_labels::pairedLabel (heading);
        if (! empty && text_style::shownWidth (monoFont (presentationContext, typography::TextRole::selector), paired) > (float) getWidth())
            paired = paired.replaceFirstOccurrenceOf (pair_labels::prefix, "PRE ");
        const juce::String shown = previewFits ? selectionPreview
            : (onSelect ? (empty ? (chooseFits ? juce::String (pair_labels::choose) : fallback) : paired)
                        : prefix + (empty ? fallback : heading));
        if (empty && onSelect)
        {
            const auto bounds = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (juce::Colour (0xff6f6248).withAlpha (editingEnabled && ! previewFits ? 0.55f : 0.32f));
            g.fillRoundedRectangle (bounds, 2.0f);
            g.setColour (COL_COPPER);
            g.drawRoundedRectangle (bounds, 2.0f, 1.0f);
        }
        paintedPreview = previewFits ? previewGeneration : 0;
        g.setFont (monoFont (presentationContext, typography::TextRole::selector));
        g.setColour (empty && onSelect ? COL_NORMAL : COL_FLORA);
        const auto textBounds = empty && onSelect
            ? getLocalBounds().reduced (pairBadgeInset (presentationContext), 0) : getLocalBounds();
        text_style::draw (g, shown, textBounds, presentationContext,
                          typography::TextRole::selector,
                          juce::Justification::centredLeft);
    }
}
