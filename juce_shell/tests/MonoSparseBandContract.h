#pragma once

inline void verifySparseMonoView()
{
    auto empty = fixture (false);
    for (auto& db : empty.mono_sum_db) db = std::numeric_limits<float>::quiet_NaN();
    auto tone = empty;
    for (int band : { 2, 8, 9, 10, 11, 15, 20, 21, 22, 23, 24, 25 })
        tone.mono_sum_db[band] = 0.0f;
    const auto output = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_SPACE_TEST_DIR", {});
    for (int width : { 300, 375, 450, 600, 900 })
    {
        const int height = width * 2 / 3;
        const auto image = render (tone, width, height, 1);
        const int difference = changedPixels (image, render (empty, width, height, 1));
        KIRIN_SPACE_REQUIRE (width == 900 ? difference > 100 : difference == 0);
        if (width != 900 || output.isEmpty()) continue;
        const juce::File directory (output);
        KIRIN_SPACE_REQUIRE (directory.createDirectory().wasOk());
        auto stream = directory.getChildFile ("hypha-space-sparse-900x600.png").createOutputStream();
        KIRIN_SPACE_REQUIRE (stream && stream->setPosition (0) && stream->truncate().wasOk());
        KIRIN_SPACE_REQUIRE (juce::PNGImageFormat().writeImageToStream (image, *stream));
    }
}

// Sparse observations occupy their own frequency bands, with no ink in an unmeasured band.
inline void verifySparseMonoBands (KirinMeterSession blank)
{
    verifySparseMonoView();
    blank.mono_sum_db[8] = 0.0f;
    blank.mono_sum_db[12] = -6.0f;
    juce::Image sparse (juce::Image::ARGB, 480, 250, true);
    juce::Graphics graphics (sparse);
    mono_sum_curve::paint (graphics, sparse.getBounds(), blank, {}, true, false, false,
                           presentation::forEditor (900, 600));
    const auto bandX = [] (int band) { return juce::roundToInt (30.0f + (float (band) + 0.5f) * 446.0f / float (KIRIN_MONO_SUM_BAND_COUNT)); };
    KIRIN_SPACE_REQUIRE (sparse.getPixelAt (bandX (8), 180).getAlpha() > 0u);
    KIRIN_SPACE_REQUIRE (sparse.getPixelAt (bandX (10), 180).getAlpha() == 0u);
    KIRIN_SPACE_REQUIRE (sparse.getPixelAt (bandX (12), 180).getAlpha() > 0u);

    blank.mono_sum_db[8] = blank.mono_sum_db[12] = std::numeric_limits<float>::quiet_NaN();
    for (const int width : { 160, 320, 480 })
    {
        const bool compact = width == 160;
        const int height = width / 2;
        const auto pitch = float (width - (compact ? 25 : 34)) / KIRIN_MONO_SUM_BAND_COUNT;
        const auto x = [=] (float index) { return int ((compact ? 22 : 30) + (index + 0.5f) * pitch); };
        const auto bottom = height - (compact ? 15 : 17);
        const auto render = [=] (const KirinMeterSession& sample, const mono_sum_history::History& history = {}) {
            juce::Image image (juce::Image::ARGB, width, height, true);
            juce::Graphics g (image);
            const auto editorWidth = width * 15 / 8;
            mono_sum_curve::paint (g, image.getBounds(), sample, history, true, compact, false,
                                   presentation::forEditor (editorWidth, editorWidth * 2 / 3));
            return image;
        };
        auto tone = blank;
        tone.mono_sum_approximate_below_hz = 100.0f;
        for (int i : { 2, 8, 9, 10, 11, 15 }) tone.mono_sum_db[i] = 0.0f;
        tone.mono_sum_db[20] = KIRIN_MONO_SUM_DISPLAY_FLOOR_DB;
        const auto bands = render (tone);
        const auto alpha = [&] (float i, int y) { return bands.getPixelAt (x (i), y).getAlpha(); };
        const juce::Colour panel { 0xff171410 };
        const auto red = [&] (float i) { return panel.overlaidWith (bands.getPixelAt (x (i), 12)).getRed(); };
        KIRIN_SPACE_REQUIRE (red (2) > panel.getRed() && red (2) < red (15));
        KIRIN_SPACE_REQUIRE (alpha (15, 12) > alpha (15, bottom - 6));
        KIRIN_SPACE_REQUIRE (alpha (20, bottom - 6) > 0 && alpha (20, bottom) == 0);
        // A contiguous island has no internal seams, with empty bands on both sides.
        for (int column = x (8); column <= x (11); ++column)
            KIRIN_SPACE_REQUIRE (bands.getPixelAt (column, bottom / 2).getAlpha() > 0);
        for (int gap : { 7, 12, 13, 14, 16, 19, 21 })
            for (int y = 6; y < bottom; ++y)
                KIRIN_SPACE_REQUIRE (alpha (float (gap), y) == 0);

        auto earlier = blank;
        earlier.mono_sum_db[14] = 0.0f;
        mono_sum_history::History recent;
        KIRIN_SPACE_REQUIRE (recent.append (earlier));
        tone.observed_frames += tone.sample_rate;
        const auto held = render (tone, recent);
        KIRIN_SPACE_REQUIRE (held.getPixelAt (x (14), 12).getAlpha() > 0);
        KIRIN_SPACE_REQUIRE (held.getPixelAt (x (14), 12).getAlpha() < alpha (15, 12));
        KIRIN_SPACE_REQUIRE (held.getPixelAt (x (15), 12) == bands.getPixelAt (x (15), 12));
        ++tone.observed_frames;
        KIRIN_SPACE_REQUIRE (render (tone, recent).getPixelAt (x (14), 12).getAlpha() == 0);

        // A single distant dropout leaves the long measured contour unchanged.
        for (auto& value : tone.mono_sum_db) value = -6.0f;
        const auto all = render (tone);
        tone.mono_sum_db[1] = std::numeric_limits<float>::quiet_NaN();
        const auto partial = render (tone);
        // As seen on the panel: a gradient over a longer path may round one level differently.
        int apart = 0;
        for (int y = 6; y < bottom; ++y)
        {
            const auto a = panel.overlaidWith (all.getPixelAt (x (20), y)), b = panel.overlaidWith (partial.getPixelAt (x (20), y));
            for (const int d : { a.getRed() - b.getRed(), a.getGreen() - b.getGreen(), a.getBlue() - b.getBlue() })
                apart = juce::jmax (apart, std::abs (d));
        }
        if (apart != 0) std::cerr << "MONO SUM contour beside a dropout: width=" << width << " levels=" << apart << std::endl;
        KIRIN_SPACE_REQUIRE (apart <= 2);
    }
}
