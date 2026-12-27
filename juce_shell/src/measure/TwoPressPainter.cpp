// Included by HyphaMeasurePainter.cpp after AutoTerrainPainter.cpp (its colours and labels).
namespace hypha::measure_face
{
namespace plot
{
// Seven steps of level: the two quiet ones, then the rest. Filled means done.
void paintLevelSteps (juce::Graphics& g, const presentation::Context& c, Box area, bool done, int minutes)
{
    auto captions = area.removeFromBottom (20);
    const int slot = area.getWidth() / 7;
    if (slot < 8) return;
    area = area.withSizeKeepingCentre (slot * 7, area.getHeight());
    captions = captions.withX (area.getX()).withWidth (area.getWidth());
    for (int i = 0; i < 7; ++i)
    {
        const auto height = juce::jmax (8, area.getHeight() * (i + 2) / 8);
        const auto bar = Box (area.getX() + slot * i, area.getBottom() - height, slot, height)
                             .reduced (juce::jmax (2, slot / 6), 0).toFloat();
        const bool quiet = i < 2;
        g.setColour (quiet ? gold.withAlpha (done ? 0.85f : 0.28f) : muted.withAlpha (0.08f));
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (quiet ? gold : muted.withAlpha (0.7f));
        g.drawRoundedRectangle (bar.reduced (0.6f), 3.0f, quiet ? 1.6f : 1.0f);
    }
    g.setColour (grid);
    g.fillRect (area.getX(), area.getBottom(), area.getWidth(), 1);
    const auto first = captions.removeFromLeft (slot * 3);
    label (g, c, i18n::tr (done ? "Quiet sounds done" : u8"Quiet sounds, up to −40 dBFS"), first, gold, 13);
    // Before the question nobody knows whether another press follows: promise nothing then.
    const auto rest = ! done ? i18n::tr ("Next: louder sounds, then measuring")
        : minutes > 0 ? i18n::tr ("After the press it runs by itself (about {minutes} min)")
                            .replace ("{minutes}", juce::String (minutes))
                      : i18n::tr ("After the press it runs by itself");
    label (g, c, rest, captions, muted, 13, juce::Justification::centredRight);
}
}
bool paintTwoPress (juce::Graphics& g, const presentation::Context& c, Box panel,
                    const MeasurePresentation& view, bool automatic)
{
    const auto face = twoPressFace (view, automatic);
    if (face == TwoPressFace::none) return false;
    using namespace plot;
    const auto boxes = askBoxes (panel);
    const auto words = [&] (const juce::String& text, Box room, float size, juce::Colour ink) {
        auto font = labelFont (labelFont (c, typography::TextRole::readout,
                                          typography::Composition::visualization), size);
        const auto shown = text_style::shownText (text);
        // A heading that nearly fits one line shrinks to it rather than breaking a phrase.
        while (size >= 14.0f && ink == juce::Colour { 0xffeee5d6 } && font.getHeight() > 12.5f
               && text_style::shownWidth (font, shown) > float (room.getWidth()))
            font = labelFont (font, font.getHeight() - 0.5f);
        while (font.getHeight() > 12.0f && text_style::shownWrappedHeight (shown, font, room.getWidth()) > room.getHeight())
            font = labelFont (font, juce::jmax (12.0f, font.getHeight() - 0.5f));
        g.setColour (ink);
        g.setFont (labelFont (font, font.getHeight()));
        text_style::drawLines (g, shown, room, juce::Justification::centred, 2, text_style::LabelPolicy::fixed);
    };
    const juce::Colour ivory { 0xffeee5d6 };
    const bool asking = face == TwoPressFace::ask;
    words (i18n::tr (asking ? "Did the master meter stay still?" : "Checking with quiet sounds."),
           boxes.title, boxes.titleSize, ivory);
    // While the answer button is grey, its reason takes the hint's place.
    const bool greyed = asking && view.disabledReason.isNotEmpty() && view.disabledReason
        != MeasureLayout::confirmationHelp (true, i18n::current() == i18n::Language::japanese, true);
    if (asking)
        words (greyed ? view.disabledReason.replace ("\n", " ") : i18n::tr ("If it moved or you heard a sound, press Stop, then check sends and monitoring."),
               boxes.hint, boxes.noteSize, greyed ? gold : muted);
    else
        words (i18n::tr ("Watch the master meter."), boxes.buttons, boxes.titleSize, gold);
    if (automatic && ! boxes.figure.isEmpty())
        paintLevelSteps (g, c, boxes.figure, asking, view.autoPlanMinutes);
    return true;
}
}
