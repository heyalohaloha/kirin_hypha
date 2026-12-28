    int countExactPixels (const juce::Image& image, juce::Colour colour)
    {
        int count = 0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
                if (image.getPixelAt (x, y).getARGB() == colour.getARGB())
                    ++count;
        return count;
    }
#include "TestPathBudget.h"
    bool nearRgb (juce::Colour pixel, juce::Colour target)
    {
        return hypha::tests::isReferenceCurveInk (pixel, target);
    }
    int countColourRunsAcross (const juce::Image& image,
                               juce::Rectangle<int> requested,
                               juce::Colour target)
    {
        const auto area = requested.getIntersection (image.getBounds());
        int runs = 0;
        bool previousColumn = false;
        for (int x = area.getX(); x < area.getRight(); ++x)
        {
            bool currentColumn = false;
            for (int y = area.getY(); y < area.getBottom(); ++y)
                currentColumn = currentColumn || nearRgb (image.getPixelAt (x, y), target);
            if (currentColumn && ! previousColumn)
                ++runs;
            previousColumn = currentColumn;
        }
        return runs;
    }
    int countColourColumnsAcross (const juce::Image& image,
                                  juce::Rectangle<int> requested,
                                  juce::Colour target)
    {
        const auto area = requested.getIntersection (image.getBounds());
        int columns = 0;
        for (int x = area.getX(); x < area.getRight(); ++x)
        {
            bool currentColumn = false;
            for (int y = area.getY(); y < area.getBottom(); ++y)
                currentColumn = currentColumn || nearRgb (image.getPixelAt (x, y), target);
            columns += currentColumn ? 1 : 0;
        }
        return columns;
    }
    int countDifferentPixels (const juce::Image& a, const juce::Image& b)
    {
        KIRIN_REQUIRE (a.getBounds() == b.getBounds());
        int count = 0;
        for (int y = 0; y < a.getHeight(); ++y)
            for (int x = 0; x < a.getWidth(); ++x)
                if (a.getPixelAt (x, y).getARGB() != b.getPixelAt (x, y).getARGB())
                    ++count;
        return count;
    }
    void verifyReferencePreparationStates()
    {
        using namespace hypha;
        using reference_audition::RuntimeState;
        using reference_audition::AuditionPageState;
        reference_audition::Snapshot role {};
        role.state = RuntimeState::verifying;
        const auto preparing = metric_needle::unmeasured (role, role);
        KIRIN_REQUIRE (preparing.status == metric_needle::Status::measuring);
        KIRIN_REQUIRE (preparing.reason == "preparing");
        role.state = RuntimeState::waiting;
        role.rejectionCode = "reference_version_unselected";
        const auto noSelection = metric_needle::unmeasured (role, role);
        KIRIN_REQUIRE (noSelection.reason == "select_reference_post");
        role.state = RuntimeState::ready;
        role.rejectionCode = {};
        role.auditionPages = AuditionPageState::readFailed;
        const auto failed = metric_needle::unmeasured (role, role);
        KIRIN_REQUIRE (failed.status == metric_needle::Status::unavailable);
        KIRIN_REQUIRE (failed.reason == "read_failed");
        role.auditionPages = AuditionPageState::waiting;
        KIRIN_REQUIRE (metric_needle::unmeasured (role, role).status == metric_needle::Status::measuring);
    }

    void verifySpectrumApertureRow()
    {
        KirinSpectrumView frame {};
        frame.status = KIRIN_SPECTRUM_ACTIVE;
        frame.has_data = 1;
        frame.sample_rate = 48'000;
        frame.aperture_samples = 4'096;
        frame.fft_size = 8'192;
        const auto context = hypha::presentation::forEditor (ui::editorWidth, ui::editorHeight);

        for (const auto height : { 139.0f, 140.0f, 160.0f })
        {
            const juce::Rectangle<float> plot (12.0f, 12.0f, hypha::spectrum_terrain::minimumPlotWidth + 20.0f, height);
            juce::Image backing (juce::Image::ARGB, 468, 184, true);
            juce::Graphics back (backing);
            const auto reserved = hypha::spectrum_terrain::paintInstrumentNotes (
                back, plot, frame, true, context, false, true);
            juce::Image empty (juce::Image::ARGB, 468, 184, true);
            // The formula and the window are told by the pointer's note (analysisFacts), so no row of
            // the plot is kept for them and its background stays untouched.
            KIRIN_REQUIRE (reserved.isEmpty());
            KIRIN_REQUIRE (countDifferentPixels (backing, empty) == 0);
            const auto drawn = [&] (const KirinSpectrumView& view)
            {
                auto image = backing.createCopy();
                juce::Graphics ink (image);
                hypha::spectrum_terrain::paintInstrumentNotes (ink, plot, view, true, context);
                return image;
            };
            const auto rendered = drawn (frame);
            // Only the corner marks remain, and only where the plot is tall enough for them.
            KIRIN_REQUIRE ((countDifferentPixels (rendered, empty) > 0) == (height >= 140.0f));
            const auto middle = plot.reduced (12.0f).toNearestInt();
            KIRIN_REQUIRE (countDifferentPixels (rendered.getClippedImage (middle), empty.getClippedImage (middle)) == 0);
            auto changedFrame = frame;
            changedFrame.aperture_samples *= 2;
            KIRIN_REQUIRE (countDifferentPixels (rendered, drawn (changedFrame)) == 0);
            KIRIN_REQUIRE (hypha::spectrum_terrain::analysisFacts (frame, true, false)
                           != hypha::spectrum_terrain::analysisFacts (changedFrame, true, false));
        }
    }
