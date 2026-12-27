#pragma once
// Included inside plot (the AUTO face only; SIGNAL and SOUND keep label()).
// MEASURE's AUTO face is shown at 300% and up. There every word of it is 2 px
// larger than on the small panels (owner: the text was hard to read).
inline int faceUp (const presentation::Context& c) noexcept
{
    return c.logicalWidth >= 900 && c.logicalHeight >= 600 ? 2 : 0;
}
inline void faceLabel (juce::Graphics& g, const presentation::Context& c, const juce::String& text, Box bounds,
                       juce::Colour ink, float size, juce::Justification align = juce::Justification::centredLeft)
{
    label (g, c, text, bounds, ink, size + float (faceUp (c)), align);
}
// A card with no value and a reason wider than itself: the reason takes two lines.
inline bool faceReason (juce::Graphics& g, const presentation::Context& c, const juce::String& text, Box bounds, float size)
{
    const auto base = labelFont (c, typography::TextRole::readout, typography::Composition::visualization);
    const float px = size + float (faceUp (c));
    if (text_style::shownWidth (labelFont (base, px), text) <= float (bounds.getWidth())) return false;
    g.setColour (muted);
    g.setFont (labelFont (base, px));
    text_style::drawLines (g, text, bounds, juce::Justification::centredLeft, 2);
    return true;
}
// A level range with its unit that is wider than the card at the value's smallest size: the numbers keep
// the value line and the unit moves to the state line (the whole unit where it fits).
inline void faceRange (const presentation::Context& c, juce::String& value, juce::String& note, int width, float size)
{
    const auto at = value.indexOf (" dBFS");
    const auto font = labelFont (c, typography::TextRole::readout, typography::Composition::visualization);
    if (faceUp (c) == 0 || at < 0 || text_style::shownWidth (labelFont (font, 15.f), displaySigns (value)) <= float (width)) return;
    const auto unit = value.substring (at + 1);
    value = value.substring (0, at);
    const auto whole = unit + "  " + note;
    note = text_style::shownWidth (labelFont (font, size + float (faceUp (c))), whole) <= float (width) ? whole : "dBFS  " + note;
}
// A card's words follow the room it really has. Sizes are before faceUp() (faceLabel and valueLabel add
// it); rows are final heights. Small faces and cards with a graph keep the sizes they had.
struct CardType { float name, value, note; int nameRow, valueRow, noteRow; };
inline CardType cardType (int up, int height, bool graph, bool noted) noexcept
{
    const bool tall = up > 0 && ! graph && height >= 66;
    if (noted) return tall ? CardType { 14.f, 22.f, 13.f, 20, 28, 18 } : CardType { 12.f, 16.f, 12.f, 12 + up, 15 + up, 12 + up };
    if (tall) return { 16.f, 26.f, 12.f, 23, 33, 0 };
    if (up > 0 && ! graph) return { 14.f, 21.f, 12.f, 18, 25, 0 };
    return { 12.5f, 17.5f, 12.f, (graph ? 14 : 17) + up, (graph ? 18 : 22) + up, 0 };
}
