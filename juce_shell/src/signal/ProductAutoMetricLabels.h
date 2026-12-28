// Format a numeric upper endpoint, never nearest rounding. No result values are changed.
inline juce::String ceilingHundredthText (double value)
{
    if (! std::isfinite (value)) return juce::String::fromUTF8 (u8"—");
    auto units = std::ceil (value * 100.0);
    if (! std::isfinite (units)) return juce::String::fromUTF8 (u8"—");
    // The multiplication can round to an integer below the exact raw endpoint.
    // FMA recovers its residual even on Apple Silicon where long double == double.
    if (std::fma (value, 100.0, -units) > 0.0) units += 1.0;
    const auto upper = units / 100.0;
    return hypha::display_number::fixedAscii (upper == 0.0 ? 0.0 : upper, 2);
}
inline juce::String dynamicsLabel (const NativeResult& p)
{
    // Never zero for what was not read: "--" for a missing direction, "<=" for
    // a time faster than the 1 ms window.
    const auto value = [&] (int n) {
        if ((p.qualifier & (16u << (n / 2))) != 0)
            return juce::String::fromUTF8 (u8"\u2014");
        if ((p.qualifier & (64u << n)) != 0)
            return "<=" + ceilingHundredthText (p.levels[1][n]);
        if ((p.qualifier & (1u << n)) != 0)
            return hypha::display_number::fixedAscii (p.levels[0][n], 2) + "..." + hypha::display_number::fixedAscii (p.levels[2][n], 2);
        return hypha::display_number::fixedAscii (p.levels[1][n], 2);
    };
    return "63% / 10-90%  A " + value (0) + "/" + value (1) + " R " + value (2) + "/" + value (3) + " ms";
}
inline juce::String distortionLabel (const NativeResult& p)
{
    const auto& t = p.levels[0];
    if (! std::isfinite (t[2]) || t[2] <= 0. || t[2] > 20000.) return {};
    auto text = juce::String ("THD ");
    switch (p.qualifier)
    {
        case 1: text << hypha::display_number::fixedAscii (t[0], 2) << " dB"; break;
        case 2: text << hypha::display_number::fixedAscii (t[0], 2) << " ... " << hypha::display_number::fixedAscii (t[1], 2) << " dB"; break;
        case 3: text << floorText (t[0]); break;
        case 4: text << "OUT OF RANGE"; break;
        default: text << juce::String::fromUTF8 (u8"—"); break;
    }
    text << " / " << hypha::display_number::fixedAscii (t[2] / 1000., 2) << " kHz";
    return text;
}
