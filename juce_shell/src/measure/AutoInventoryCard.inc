void card (juce::Graphics& g, const presentation::Context& c, Box area,
           const juce::String& name, const juce::String& reading,
           const std::vector<float>& trend = {}, bool hasFloorBound = false,
           const juce::String& state = {}, const juce::String& detail = {}, const juce::String& channel = {})
{
    const auto box = area.toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff241e16), box.getTopLeft(),
                                            juce::Colour (0xff15120f), box.getBottomRight(), false));
    g.fillRoundedRectangle (box, 4);
    g.setColour (grid);
    g.drawRoundedRectangle (box.reduced (0.5f), 4, 1);
    const bool threeLines = state.isNotEmpty() || detail.isNotEmpty();
    auto r = area.reduced (7, threeLines ? 2 : 3);
    const int up = faceUp (c);
    const bool graph = trend.size() >= 2 && r.getHeight() >= (threeLines ? 48 : 42) + up;
    const auto valueLabel = [&] (const juce::String& value, Box slot, float preferred)
    {
        const auto font = labelFont (c, typography::TextRole::readout, typography::Composition::visualization);
        const auto shown = displaySigns (value);
        // Units stay visible: 12 px floor as label(); a wide face keeps the size it had before the words grew.
        const float floor = up > 0 ? 15.f : 12.f;
        preferred += float (up);
        // Kana and kanji fill their whole height; one step smaller keeps the rows apart.
        for (auto at = value.getCharPointer(); ! at.isEmpty(); ++at)
            if (*at >= 0x3041 && *at != 0x30fb) { preferred = juce::jmax (floor, preferred - 2.f); break; }
        while (preferred > floor && text_style::shownWidth (labelFont (font, preferred), shown) > float (slot.getWidth()))
            preferred = juce::jmax (floor, preferred - .5f);
        label (g, c, value, slot, gold, preferred);
    };
    const auto headingLabel = [&] (const juce::String& value, Box slot, float px)
    {
        if (channel.isNotEmpty())
        {
            const auto face=labelFont(labelFont(c, typography::TextRole::readout, typography::Composition::visualization), 12.f + float(up));
            const auto want=int(std::ceil(text_style::shownWidth(face,channel)))+4;
            const auto width=juce::jmin(slot.getWidth(),want);
            faceLabel(g,c,channel,slot.removeFromRight(width),gold,12.f);
            if(slot.getWidth()>4)slot.removeFromRight(4);
        }
        if(slot.getWidth()>0)faceLabel(g,c,value,slot,muted,px);
    };
    const auto limit = juce::String::fromUTF8 (u8"   ≤");
    const bool titled = name.startsWith ("THD ") && name.contains (limit) && name.endsWith ("Hz");
    const bool gridThd = reading.startsWith ("THD ") && reading.contains (" / ") && reading.endsWith (" kHz");
    const bool toneThd = reading.startsWith ("THD ") && reading.contains (" 20 Hz - ") && reading.endsWith (" kHz");
    if (detail.isNotEmpty())
    {
        const auto font = labelFont (labelFont (c, typography::TextRole::readout, typography::Composition::visualization), float (12 + up));
        const auto heading = state.isEmpty() || text_style::shownWidth (font, name + "  " + state) > float (r.getWidth())
                           ? name : name + "  " + state;
        headingLabel(heading,r.removeFromTop(12+up),12);
        valueLabel (reading.replace (" ... ", juce::String::fromUTF8 (u8"…")), r.removeFromTop (15 + up), 15);
        faceLabel (g, c, detail, r.removeFromTop (12 + up), muted, 12);
    }
    else if (! hasFloorBound && (titled || gridThd || toneThd))
    {
        const auto divider = gridThd ? " / " : " 20 Hz - ";
        auto title = titled ? name.upToFirstOccurrenceOf (limit, false, false) : name;
        auto value = titled ? reading : reading.upToFirstOccurrenceOf (divider, false, false);
        const auto upper = titled ? name.fromFirstOccurrenceOf (limit, false, false)
                                  : reading.fromFirstOccurrenceOf (divider, false, false);
        if (! titled && value.startsWith ("THD "))
        {
            title = juce::String ("THD") + title.fromFirstOccurrenceOf ("   ", true, false);
            value = value.substring (4);
        }
        // Keep the upper-bound number, unit and inequality together at the normal readout floor.
        // If only the explanatory suffix overflows, move that same meaning to the spare heading.
        // The retained reading (and its accessible full text) stays untouched. (H784)
        const bool jp = i18n::current() == i18n::Language::japanese;
        const auto floorQualifier = jp ? juce::String::fromUTF8 (u8"（測定限界）") : juce::String (" (limit)");
        const auto readoutFace = labelFont (c, typography::TextRole::readout, typography::Composition::visualization);
        const auto minimum = labelFont (readoutFace, up > 0 ? 15.f : 12.f);
        if (! titled && value.endsWith (floorQualifier)
            && text_style::shownWidth (minimum, displaySigns (value)) > float (r.getWidth()))
        {
            const auto bound = value.dropLastCharacters (floorQualifier.length());
            const auto heading = title + (jp ? juce::String::fromUTF8 (u8" 測定限界") : juce::String (" limit"));
            const bool boundFits = text_style::shownWidth (minimum, displaySigns (bound)) <= float (r.getWidth());
            const auto headingFace = labelFont (readoutFace, float (12 + up));
            const float beside = channel.isEmpty() ? 0.f : std::ceil (text_style::shownWidth (headingFace, channel)) + 8.f;
            const bool headingFits = text_style::shownWidth (headingFace, heading) <= float (r.getWidth()) - beside;
            if (boundFits && headingFits) { title = heading; value = bound; }
        }
        headingLabel(title,r.removeFromTop(12+up),12.f);
        valueLabel (value.replace (" ... ", juce::String::fromUTF8 (u8"…")), r.removeFromTop (15 + up), value.contains (" ... ") ? 12.f : 15.f);
        const auto prefix = toneThd ? juce::String::fromUTF8 (u8"20 Hz – ") : juce::String::fromUTF8 (u8"≤ ");
        faceLabel (g, c, prefix + upper, r.removeFromTop (12 + up), muted, 12.f);
    }
    else if (hasFloorBound)
    {
        const auto upper = i18n::current() == i18n::Language::japanese
                         ? juce::String::fromUTF8 (u8"限界 < −144 dBFS") : juce::String::fromUTF8 (u8"Limit < −144 dBFS");
        headingLabel(name,r.removeFromTop(12+up),12.f);
        valueLabel (reading, r.removeFromTop (15 + up), 15.f);
        faceLabel (g, c, upper, r.removeFromTop (12 + up), muted, 12.f);
    }
    else if (state.isNotEmpty())
    {
        const auto t = cardType (up, r.getHeight(), graph, true);
        if (! graph && r.getHeight() > t.nameRow + t.valueRow + t.noteRow + 1) r = r.withSizeKeepingCentre (r.getWidth(), t.nameRow + t.valueRow + t.noteRow + 1);
        headingLabel(name,r.removeFromTop(t.nameRow),t.name);
        if (up > 0 && reading == juce::String::fromUTF8 (u8"—") && faceReason (g, c, state, r, t.note)) return;
        auto value = reading.replace (" ... ", juce::String::fromUTF8 (u8"…"));
        auto note = state;
        faceRange (c, value, note, r.getWidth(), t.note);
        valueLabel (value, r.removeFromTop (t.valueRow), t.value);
        faceLabel (g, c, note, r.removeFromTop (t.noteRow), muted, t.note);
    }
    else
    {
        const auto t = cardType (up, r.getHeight(), graph, false);
        if (! graph && r.getHeight() > t.nameRow + t.valueRow) r = r.withSizeKeepingCentre (r.getWidth(), t.nameRow + t.valueRow);
        headingLabel(name,r.removeFromTop(t.nameRow),t.name);
        valueLabel (reading, r.removeFromTop (t.valueRow), t.value);
    }
    if (! graph || r.getHeight() < 4) return;
    // trend is the worker's projection of this row's ResultSeries; a gap is NaN: invent no sample, bridge no gap.
    auto lo = std::numeric_limits<float>::infinity(), hi = -lo;
    for (const auto value : trend)
        if (std::isfinite (value)) { lo = std::min (lo, value); hi = std::max (hi, value); }
    if (! std::isfinite (hi - lo)) return;
    // A change too small for the printed value must not fill the card: 3.0002 to 3.0000 dB is a level line.
    const auto least = std::max (0.01f * std::max (std::abs (lo), std::abs (hi)), reading.contains ("dB") ? 0.1f : 0.f);
    if (hi > lo && hi - lo < least)
    {
        const auto middle = lo + (hi - lo) * 0.5f;
        lo = middle - least * 0.5f; hi = middle + least * 0.5f;
    }
    curve_runs::Trace shape;
    for (std::size_t i = 0; i < trend.size(); ++i)
    {
        if (! std::isfinite (trend[i])) { shape.gap(); continue; }
        const float level = hi > lo ? (trend[i] - lo) / (hi - lo) : 0.5f;
        const Dot pt { float (r.getX()) + float (r.getWidth()) * float (i) / float (trend.size() - 1),
                       float (r.getBottom() - 1) - float (r.getHeight() - 2) * level };
        shape.add (pt);
    }
    g.setColour (gold.withAlpha (0.12f));
    g.strokePath (shape.path(), juce::PathStrokeType (3.f));
    g.setColour (gold);
    g.strokePath (shape.path(), juce::PathStrokeType (1.15f));
}
