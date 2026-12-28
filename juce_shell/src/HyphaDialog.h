#pragma once

#include "HyphaLanguage.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTextLookAndFeel.h"
#include "HyphaDialogWords.h"
#include "HyphaTheme.h"

#include <memory>

// Every window Hypha asks or tells something in: one dark Hypha panel, the one action in gold, and
// whatever discards something kept apart at the right. It asks inside the plug-in's own picture; only
// a picture too small for it gets a window of its own, above the DAW's. The owner keeps it in a
// unique_ptr, so closing the owner closes it.
namespace hypha::dialog
{
// plain: Cancel or Later. primary: the action the window asks for. discard: removes something.
enum class Kind { plain, primary, discard };

inline const juce::Identifier& kindKey()
{
    static const juce::Identifier key ("hyphaDialogKind");
    return key;
}
inline Kind kindOf (const juce::Component& button)
{
    return static_cast<Kind> (static_cast<int> (button.getProperties().getWithDefault (kindKey(), 0)));
}
inline juce::Font face (typography::TextRole role, float height)
{
    const auto context = presentation::defaultContext();
    return labelFont (i18n::current() == i18n::Language::japanese ? nativeTextFont (context, role)
                                                                  : labelFont (context, role), height);
}

class LookAndFeel : public TextLookAndFeel
{
public:
    LookAndFeel()
    {
        setColour (juce::AlertWindow::textColourId, COL_NORMAL);
        setColour (juce::TextEditor::backgroundColourId, kFieldFill);
        setColour (juce::TextEditor::textColourId, COL_NORMAL);
        setColour (juce::TextEditor::outlineColourId, COL_MUTED);
        setColour (juce::TextEditor::focusedOutlineColourId, COL_FLORA_BR);
        setColour (juce::CaretComponent::caretColourId, COL_FLORA_BR);
    }
    void drawAlertBox (juce::Graphics& g, juce::AlertWindow& window, const juce::Rectangle<int>&,
                       juce::TextLayout& words) override
    {
        g.fillAll (BG);
        surface_material::paintPanel (g, window.getLocalBounds().toFloat().reduced (1.0f), 0.96f, 4.0f);
        words.draw (g, window.getLocalBounds().withTrimmedTop (24).withTrimmedBottom (getAlertWindowButtonHeight() + 20)
                           .reduced (1, 0).toFloat());
    }
    int getAlertBoxWindowFlags() override { return juce::ComponentPeer::windowHasDropShadow; }
    juce::Font getAlertWindowTitleFont() override { return face (typography::TextRole::body, 19.0f); }
    juce::Font getAlertWindowMessageFont() override { return face (typography::TextRole::body, 16.0f); }
    juce::Font getAlertWindowFont() override { return face (typography::TextRole::body, 14.0f); }
    int getAlertWindowButtonHeight() override { return 34; }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return face (typography::TextRole::action, 15.0f); }
    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                               bool highlighted, bool down) override
    {
        const auto area = button.getLocalBounds().toFloat().reduced (1.0f);
        surface_material::paintControl (g, area, highlighted, down, false);
        if (kindOf (button) != Kind::primary) // every button reads as one that can be pressed
        {
            g.setColour (COL_TEXT_SECONDARY.withAlpha (highlighted ? 0.9f : 0.6f));
            g.drawRoundedRectangle (area.reduced (0.5f), 3.0f, 1.0f);
        }
        else
        {
            g.setColour (COL_FLORA_BR.withAlpha (highlighted ? 0.24f : 0.15f));
            g.fillRoundedRectangle (area, 3.0f);
            g.setColour (COL_FLORA_BR);
            g.drawRoundedRectangle (area.reduced (0.75f), 3.0f, 1.5f);
        }
        if (button.hasKeyboardFocus (true))
        {
            g.setColour (COL_SPECTRUM_DELTA_BR.withAlpha (0.92f));
            g.drawRoundedRectangle (area.reduced (1.0f), 3.0f, 1.0f);
        }
    }
    void drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool) override
    {
        g.setColour (kindOf (button) == Kind::primary ? COL_FLORA_BR : COL_NORMAL);
        const auto font = getTextButtonFont (button, button.getHeight());
        g.setFont (labelFont (font, font.getHeight()));
        text_style::drawText (g, button.getButtonText(), button.getLocalBounds(), juce::Justification::centred, false);
    }
};

// Holds the look so it outlives the AlertWindow that draws through it.
struct LookHolder { LookAndFeel look; };

class Window : private LookHolder, public juce::AlertWindow
{
public:
    static constexpr int edge = 20, gap = 12, apart = 48;
    Window (const juce::String& title, const juce::String& message, juce::Component* owner)
        : juce::AlertWindow (title, {}, juce::MessageBoxIconType::NoIcon, owner),
          words (message, look.getAlertWindowMessageFont())
    {
        setLookAndFeel (&look);
        addCustomComponent (&words);
        setDescription (message); // what a screen reader says after the title
        setAlwaysOnTop (true);    // never behind the DAW's window
    }
    ~Window() override { removeCustomComponent (0); setLookAndFeel (nullptr); }
    const Words& shownWords() const noexcept { return words; }

    void add (const juce::String& label, int result, Kind kind, const juce::KeyPress& first = {},
              const juce::KeyPress& second = {})
    {
        addButton (label, result, first, second);
        auto* button = getButton (getNumButtons() - 1);
        button->getProperties().set (kindKey(), static_cast<int> (kind));
        button->setTitle (i18n::tr (label));
        place();
    }
    // In Logic a window of its own could end up behind the plug-in's window: the question that stops
    // every button was then out of sight. Inside the picture it is always in front of what it stops.
    static constexpr float smallest = 0.7f;
    bool settleInside (juce::Component& owner)
    {
        const auto room = owner.getLocalBounds().reduced (6).toFloat();
        const auto scale = juce::jmin (1.0f, room.getWidth() / (float) getWidth(), room.getHeight() / (float) getHeight());
        if (scale < smallest) return false;
        removeFromDesktop();
        setDropShadowEnabled (false);
        shade.setAlwaysOnTop (true);
        shade.setBounds (owner.getLocalBounds());
        owner.addChildComponent (shade);
        owner.addChildComponent (*this);
        setTopLeftPosition (0, 0);
        setTransform (juce::AffineTransform::scale (scale).translated (
            std::round (room.getCentreX() - (float) getWidth() * scale * 0.5f),
            std::round (room.getCentreY() - (float) getHeight() * scale * 0.5f)));
        shade.setVisible (isVisible());
        return true;
    }
    bool inside() const noexcept { return getParentComponent() != nullptr; }
    void visibilityChanged() override { if (isVisible()) place(); shade.setVisible (isVisible() && inside()); }
    // What the question does not use stays with it: a shortcut must not reach the picture it stops.
    bool keyPressed (const juce::KeyPress& key) override { return juce::AlertWindow::keyPressed (key) || inside(); }
    void mouseDown (const juce::MouseEvent& e) override { if (! inside()) juce::AlertWindow::mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { if (! inside()) juce::AlertWindow::mouseDrag (e); }
    void lookAndFeelChanged() override { juce::AlertWindow::lookAndFeelChanged(); place(); }

private:
    struct Shade final : juce::Component
    { void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black.withAlpha (0.55f)); } };
    Words words;
    Shade shade; // the picture behind the question, dimmed

    // The buttons in the order added, from the left; what discards stands alone at the right.
    void place()
    {
        int kept = 0, discarded = 0;
        for (int i = 0; i < getNumButtons(); ++i)
        {
            auto* button = getButton (i);
            const auto width = juce::jmax (96, juce::roundToInt (std::ceil (text_style::shownWidth (
                look.getAlertWindowFont().withHeight (15.0f), button->getButtonText()))) + 36);
            button->setSize (width, look.getAlertWindowButtonHeight());
            (kindOf (*button) == Kind::discard ? discarded : kept) += width + gap;
        }
        const auto needed = edge * 2 + kept + discarded + (discarded > 0 ? apart : 0) - (discarded > 0 ? gap * 2 : gap);
        if (needed > getWidth()) setBounds (getBounds().withSizeKeepingCentre (needed, getHeight()));
        words.setTopLeftPosition ((getWidth() - words.getWidth()) / 2, words.getY());
        const auto y = getHeight() - look.getAlertWindowButtonHeight() - 16;
        // Without anything to discard the row is centred; with it, the two groups take the two ends.
        int left = discarded > 0 ? edge : (getWidth() - (kept - gap)) / 2;
        int right = getWidth() - edge;
        for (int i = 0; i < getNumButtons(); ++i)
        {
            auto* button = getButton (i);
            if (kindOf (*button) == Kind::discard)
            {
                button->setTopLeftPosition (right - button->getWidth(), y);
                right -= button->getWidth() + gap;
            }
            else
            {
                button->setTopLeftPosition (left, y);
                left += button->getWidth() + gap;
            }
        }
    }
};

inline void centre (juce::AlertWindow& window, juce::Component& owner)
{
    window.centreAroundComponent (&owner, window.getWidth(), window.getHeight());
}

// Puts the question in front of the user; an answer closes it.
inline void ask (juce::AlertWindow& window, juce::Component& owner, juce::ModalComponentManager::Callback* answered = nullptr)
{
    if (auto* own = dynamic_cast<Window*> (&window)) own->settleInside (owner);
    window.enterModalState (true, answered, false);
    const juce::Component::SafePointer<juce::AlertWindow> safe (&window);
    juce::ModalComponentManager::getInstance()->attachCallback (&window, juce::ModalCallbackFunction::create ([safe] (int)
    { if (safe != nullptr) safe->setVisible (false); })); // runs before `answered`, which may let the window go
}

// Something to read; Return and Escape close it.
inline std::unique_ptr<juce::AlertWindow> info (juce::Component& owner, const juce::String& title,
                                                const juce::String& words)
{
    auto window = std::make_unique<Window> (title, words, &owner);
    window->add (i18n::tr ("Close"), 0, Kind::primary, juce::KeyPress (juce::KeyPress::returnKey),
                 juce::KeyPress (juce::KeyPress::escapeKey));
    centre (*window, owner);
    return window;
}

// RESET discards the running measurement: nothing is gold, and Return answers the focused Cancel.
inline std::unique_ptr<juce::AlertWindow> meterReset (juce::Component& owner)
{
    auto window = std::make_unique<Window> ("RESET", i18n::tr ("Reset Meter Session?") + "\n"
        + i18n::tr ("Starts a new Meter Session and clears I, LRA, MAX, SONG and history. Saved results are unchanged."), &owner);
    window->add ("CANCEL", 0, Kind::plain, juce::KeyPress (juce::KeyPress::escapeKey));
    window->add ("RESET", 1, Kind::discard);
    centre (*window, owner);
    return window;
}

// Answers 1 only for Replace.
inline std::unique_ptr<juce::AlertWindow> replaceImage (juce::Component& owner, const juce::String& fileName)
{
    auto window = std::make_unique<Window> (i18n::tr ("Replace existing image?"),
        i18n::tr ("A file with this name already exists. Replace it?") + "\n\n" + fileName, &owner);
    window->add (i18n::tr ("Cancel"), 0, Kind::plain, juce::KeyPress (juce::KeyPress::escapeKey));
    window->add (i18n::tr ("Replace"), 1, Kind::discard);
    centre (*window, owner);
    return window;
}
}
