// Internal implementation fragment: included inside the anonymous namespace of HyphaObservatoryMetrics.cpp.
void drawMetric (juce::Graphics& g,
                 juce::Rectangle<int> area,
                 const juce::String& label,
                 double value,
                 const juce::String& unit,
                 ExperienceFamily family,
                 presentation::Context presentation,
                 bool signedValue = false,
                 int decimals = 1,
                 const juce::String& textOverride = {},
                 float panelOpacity = -1.0f,
                 const juce::String& auxiliaryText = {},
                 bool verticalStack = false,
                 typography::TextRole valueRole = typography::TextRole::primaryValue,
                 const juce::String& lowerBound = {},
                 bool levelWide = false)
{
    using namespace maximum_peak_display;
    drawPanel (g, area, family, panelOpacity);
    auto labelType = labelFont (presentation, typography::TextRole::metricLabel, typography::Composition::facts);
    auto unitType = labelFont (presentation, typography::TextRole::unit, typography::Composition::facts);
    auto numberType = monoFont (presentation, valueRole, typography::Composition::facts);
    if (levelWide)
    {
        labelType = labelFont (labelType, juce::jmax (15.0f, labelType.getHeight()));
        unitType = labelFont (unitType, juce::jmax (15.0f, unitType.getHeight()));
        // 「数字を大きく」では面が高い。主の値はその高さに合わせる。
        if (valueRole == typography::TextRole::primaryValue && area.getHeight() > 100)
            numberType = labelFont (numberType, numberType.getHeight()
                * juce::jmin (1.4f, static_cast<float> (area.getHeight()) / 90.0f));
    }
    // 値が出る前の LRA は、数字の場所に「—」、単位の場所に残りの秒。
    const bool waiting = textOverride.endsWith (" s left") || textOverride == "Under 60 s";
    const auto state = waiting ? juce::String() : textOverride;
    const auto shownUnit = waiting ? textOverride : unit;
    const auto numeric = waiting ? hypha::emDash() : valueText (value, decimals, signedValue);
    const auto present = std::isfinite (value) || lowerBound.isNotEmpty();
    const auto widest = steadyTemplate (numeric, unit, signedValue || numeric.startsWithChar ('-'));
    if (widest.isNotEmpty() && lowerBound.isEmpty())
    {
        const auto side = verticalStack || area.getWidth() < 180 ? 0 : juce::jmin (46, area.getWidth() / 3);
        const auto room = area.getWidth() - side - (verticalStack ? 8 : 10);
        const auto need = juce::jmax (tabularTextWidth (numberType, numeric), tabularTextWidth (numberType, widest));
        numberType = bounded_text::fitFont (numberType, static_cast<float> (room), need);
    }
    const auto steady = [&] (juce::Rectangle<float> box) {
        return widest.isEmpty() || lowerBound.isNotEmpty() ? box
            : steadyArea (box, tabularTextWidth (numberType, numeric), tabularTextWidth (numberType, widest)); };
    if (verticalStack)
    {
        const auto labelHeight = juce::jlimit (14, 18, area.getHeight() / 4);
        const auto unitHeight = juce::jlimit (14, 16, area.getHeight() / 5);
        const auto labelArea = area.removeFromTop (labelHeight);
        const auto unitArea = area.removeFromBottom (state.isEmpty() ? unitHeight : 0);
        g.setColour (COL_TEXT_TERTIARY);
        g.setFont (labelFont (labelType, labelType.getHeight()));
        text_style::drawText (g, label, labelArea.reduced (4, 0), juce::Justification::centred);
        g.setColour (present ? COL_OBSERVATORY_VALUE : COL_MUTED);
        // 「dBTP 以上」は和文が下へ伸びる。枠と取っ手に触れないように少し上げる。
        const auto unitBox = unitArea.reduced (3, 0).toFloat().translated (0.0f, lowerBound.isNotEmpty() ? -3.0f : 0.0f);
        const auto peak = appearance (shownUnit, lowerBound, unitType, unitBox.getWidth());
        if (state.isNotEmpty())
            bounded_text::metricState (g, state, area.reduced (4, 0).toFloat(), presentation,
                                       valueRole, juce::Justification::centred);
        else
            paintNumber (g, numberType, numeric, lowerBound, peak.prefix,
                         steady (area.reduced (4, 0).toFloat()), juce::Justification::centred);
        g.setFont (labelFont (unitType, unitType.getHeight()));
        // A second figure of the same quantity (PSR's SONG) takes the unit row, with the unit when
        // both fit.
        const auto withUnit = i18n::tr (auxiliaryText) + " " + shownUnit;
        const auto bottom = auxiliaryText.isEmpty() ? peak.unit
            : text_style::shownWidth (g.getCurrentFont(), withUnit) <= unitArea.getWidth() - 6
                ? withUnit : auxiliaryText;
        g.setColour (waiting ? COL_OBSERVATORY_VALUE : auxiliaryText.isEmpty() ? COL_TEXT_TERTIARY : COL_TEXT_SECONDARY);
        if (state.isEmpty())
            paintUnit (g, bottom, lowerBound, unitBox, juce::Justification::centred);
        return;
    }
    const auto labelArea = area.removeFromTop (juce::jmax (14, area.getHeight() / 4));
    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (labelFont (labelType, labelType.getHeight()));
    const auto labelBox = labelArea.reduced (6, 1).toFloat();
    const auto labelWidth = std::ceil (text_style::shownWidth (labelType, label)) + 1.0f;
    text_style::drawText (g, label, lowerBound.isNotEmpty() && area.getWidth() < 180
        ? labelBox.withWidth (juce::jmin (labelBox.getWidth(), labelWidth)) : labelBox, juce::Justification::centredLeft);
    if (auxiliaryText.isNotEmpty())
    {
        const auto auxiliaryHeight = juce::jlimit (10, 14, area.getHeight() / 3);
        const auto auxiliaryArea = area.removeFromBottom (auxiliaryHeight);
        g.setColour (COL_TEXT_SECONDARY);
        g.setFont (labelFont (presentation, typography::TextRole::status,
                              typography::Composition::facts));
        text_style::drawText (g, auxiliaryText, auxiliaryArea.reduced (6, 0),
                    juce::Justification::centredRight);
    }
    if (state.isNotEmpty())
    {
        g.setColour (COL_MUTED);
        bounded_text::metricState (g, state, area.reduced (5, 0).toFloat(), presentation,
                                   valueRole, juce::Justification::centred);
        return;
    }
    if (area.getWidth() < 180)
    {
        auto unitBox = labelArea.reduced (6, 1).toFloat();
        if (lowerBound.isNotEmpty())
            unitBox.removeFromLeft (juce::jmin (unitBox.getWidth(),
                labelWidth + 4.0f));
        const auto peak = appearance (shownUnit, lowerBound, unitType, unitBox.getWidth());
        g.setFont (labelFont (unitType, unitType.getHeight()));
        if (waiting) g.setColour (COL_OBSERVATORY_VALUE);
        paintUnit (g, peak.unit, lowerBound, unitBox, juce::Justification::centredRight);
        g.setColour (present ? COL_NORMAL : COL_MUTED);
        paintNumber (g, numberType, numeric, lowerBound, peak.prefix,
                     steady (area.reduced (5, 0).toFloat()), juce::Justification::centred);
        return;
    }
    const auto unitBox = area.removeFromRight (juce::jmin (46, area.getWidth() / 3)).reduced (2, 0).toFloat();
    const auto peak = appearance (shownUnit, lowerBound, unitType, unitBox.getWidth());
    g.setColour (present ? COL_NORMAL : COL_MUTED);
    paintNumber (g, numberType, numeric, lowerBound, peak.prefix,
                 area.reduced (5, 0).toFloat(), juce::Justification::centredRight);
    g.setColour (waiting ? COL_OBSERVATORY_VALUE : COL_TEXT_TERTIARY);
    g.setFont (labelFont (unitType, unitType.getHeight()));
    paintUnit (g, peak.unit, lowerBound, unitBox, juce::Justification::centredLeft);
}
