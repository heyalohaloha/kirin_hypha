#pragma once
#include "../src/HyphaComparisonPresentation.h"
#include "../src/HyphaPerceptualComponent.h"
#include "../src/HyphaSpectrumComponent.h"
#include "../src/HyphaSpectrumGeometry.h"
#include "../src/HyphaTextStyle.h"
#include <iostream>
#include <memory>
#include <stdexcept>

// While a difference cannot be shown, the picture is the picture of a view that never received one:
// axes and words stay, and no line, fill, value or MARK of an earlier difference remains.
namespace hypha::tests
{
namespace ghost
{
using live_compare::LoopPairingBlock;

inline void require (bool ok, const juce::String& why) { if (! ok) throw std::runtime_error (why.toStdString()); }

struct Shot { juce::Image image; juce::String text; };

inline Shot shoot (juce::Component& component)
{
    text_style::ShownTextLog shown;
    auto image = component.createComponentSnapshot (component.getLocalBounds());
    return { image, shown.texts().joinIntoString (" ") };
}

inline int differing (const juce::Image& a, const juce::Image& b)
{
    int count = 0;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            count += a.getPixelAt (x, y) != b.getPixelAt (x, y) ? 1 : 0;
    return count;
}

inline void save (const Shot& shot, const juce::String& name)
{
    const auto directory = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_COMPOSITE_PREVIEW_DIR", {});
    if (directory.isEmpty()) return;
    auto out = juce::File (directory).getChildFile ("ghost-" + name + ".png").createOutputStream();
    require (out && out->setPosition (0) && out->truncate().wasOk()
             && juce::PNGImageFormat().writeImageToStream (shot.image, *out), "save ghost review");
}

inline KirinSpectrumView spectrumFrame (bool low, uint8_t status, int64_t end, float offset)
{
    KirinSpectrumView frame {};
    frame.status = status;
    frame.has_data = frame.post_has_data = status == KIRIN_SPECTRUM_ACTIVE ? 1 : 0;
    frame.channels = 2; frame.sample_rate = 48000;
    frame.aperture_samples = low ? 16384 : 4096; frame.fft_size = low ? 32768 : 8192;
    frame.approximate_below_hz = low ? 8.7890625f : 35.15625f;
    frame.min_hz = low ? 20.0f : 10.0f; frame.max_hz = low ? 300.0f : 22000.0f;
    frame.presentation_end_samples = end;
    for (size_t i = 0; i < KIRIN_SPECTRUM_BAND_COUNT; ++i)
    {
        const float wave = std::sin (static_cast<float> (i) * 0.09f + offset);
        frame.pre_dbfs[i] = -30.0f + 9.0f * wave;
        frame.post_dbfs[i] = -24.0f + 6.0f * wave;
        frame.display_db[i] = 6.0f + 3.0f * wave + offset;
    }
    return frame;
}

inline void click (juce::Component& component, juce::Point<float> point)
{
    const auto now = juce::Time::getCurrentTime();
    component.mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), point,
        {}, 0, 0, 0, 0, 0, &component, &component, now, point, now, 0, false));
}

enum class Page { raw, shape, low };

inline std::unique_ptr<SpectrumComponent> spectrum (int width, Page page)
{
    auto view = std::make_unique<SpectrumComponent>();
    const auto bounds = ui_contract::spectrumPlotBounds (width, width * 2 / 3);
    view->setSize (bounds.width, bounds.height);
    view->setPresentationContext (presentation::forEditor (width, width * 2 / 3));
    view->setAbsoluteObservation (false);
    view->setSignalActive (true);
    if (page == Page::low) view->setLowScope (true);
    if (page == Page::shape)
    {
        const auto area = view->getLocalBounds().toFloat();
        const auto selector = spectrum_geometry::deltaModeBoundsFor (spectrum_geometry::plotBoundsFor (area),
            spectrum_geometry::visualScaleFor (area));
        click (*view, { selector.getRight() - 2.0f, selector.getCentreY() });
        require (view->isShapeObservationForTest(), "SHAPE selected with its real control");
    }
    return view;
}

inline int verifySpectrum (int width, const juce::String& tag)
{
    int cases = 0;
    for (const auto page : { Page::raw, Page::shape, Page::low })
    {
        const bool low = page == Page::low;
        const auto frame = [low] (uint8_t status, int64_t end, float offset) { return spectrumFrame (low, status, end, offset); };
        const auto live = [&] (int64_t end, float offset)
        {
            auto view = spectrum (width, page);
            view->setSnapshot (frame (KIRIN_SPECTRUM_ACTIVE, end, offset));
            return view;
        };
        const auto blank = [&] (uint8_t status)
        {
            auto view = spectrum (width, page);
            view->setSnapshot (frame (status, 48000, 0.0f));
            return view;
        };
        const auto preparing = shoot (*blank (KIRIN_SPECTRUM_WARMING_UP));
        const auto name = tag + "-freq" + juce::String (static_cast<int> (page));

        {
            // Pro Tools' Loop Playback: a difference that arrives is shown as without it; words alone when none does.
            auto view = live (48000, 0.0f);
            const auto shown = shoot (*view);
            view->setPairingLoopBlock (LoopPairingBlock::aaxLoop);
            require (differing (shoot (*view).image, shown.image) == 0, name + " Loop Playback keeps an arrived difference");
            view->setPairingLoopBlock (LoopPairingBlock::none);
            require (differing (shoot (*view).image, shown.image) == 0, name + " and the end of Loop Playback changes nothing");
            view->setPairingLoopBlock (LoopPairingBlock::aaxLoop);
            view->setSnapshot (frame (KIRIN_SPECTRUM_UNAVAILABLE, 52096, 0.0f));
            auto reference = blank (KIRIN_SPECTRUM_UNAVAILABLE);
            reference->setPairingLoopBlock (LoopPairingBlock::aaxLoop);
            require (differing (shoot (*view).image, shoot (*reference).image) == 0, name + " no line stays when none arrives");
            ++cases;
        }
        for (const auto block : { LoopPairingBlock::auCycle, LoopPairingBlock::auCycleShort })
        {
            auto view = live (48000, 0.0f);
            const auto before = shoot (*view);
            require (differing (before.image, preparing.image) > 500, name + " the comparison draws its lines");
            view->setPairingLoopBlock (block);
            auto reference = blank (KIRIN_SPECTRUM_WARMING_UP);
            reference->setPairingLoopBlock (block);
            const auto expected = shoot (*reference);
            const auto instruction = text_style::shownText (pairing_loop_text::status (block)).removeCharacters (" \n");
            const auto blocked = shoot (*view);
            require (differing (blocked.image, expected.image) == 0 && blocked.text == expected.text,
                     name + " the loop leaves axes and words only");
            require (blocked.text.removeCharacters (" \n").contains (instruction), name + " the loop instruction is drawn");
            // A difference that keeps arriving during the block stays hidden.
            view->setSnapshot (frame (KIRIN_SPECTRUM_ACTIVE, 52096, 0.7f));
            require (differing (shoot (*view).image, expected.image) == 0, name + " an unproven frame draws nothing");
            if (block == LoopPairingBlock::auCycle && page == Page::shape) { save (before, name + "-before"); save (blocked, name + "-blocked"); }
            view->setPairingLoopBlock (LoopPairingBlock::none);
            require (differing (shoot (*view).image, preparing.image) == 0, name + " no earlier line returns with the loop off");
            view->setSnapshot (frame (KIRIN_SPECTRUM_ACTIVE, 52096, 0.7f));
            require (differing (shoot (*view).image, preparing.image) == 0, name + " the frame held during the loop is not new");
            view->setSnapshot (frame (KIRIN_SPECTRUM_ACTIVE, 56192, 1.4f));
            require (differing (shoot (*view).image, shoot (*live (56192, 1.4f)).image) == 0,
                     name + " the recovered picture is the new frame alone");
            ++cases;
        }
        for (const auto reason : { KIRIN_COMPARISON_REASON_NO_PAIR, KIRIN_COMPARISON_REASON_PRE_BYPASSED,
                                   KIRIN_COMPARISON_REASON_PRE_INACTIVE, KIRIN_COMPARISON_REASON_LAYOUT_MISMATCH,
                                   KIRIN_COMPARISON_REASON_LAYOUT_UNKNOWN, KIRIN_COMPARISON_REASON_AUDITION_ACTIVE })
        {
            const auto status = comparison_presentation::spectrumStatusText (
                KIRIN_COMPARISON_STATE_REJECTED, static_cast<uint8_t> (reason));
            auto view = live (48000, 0.0f);
            view->setComparisonStatus (status);
            auto reference = blank (KIRIN_SPECTRUM_WARMING_UP);
            reference->setComparisonStatus (status);
            require (differing (shoot (*view).image, shoot (*reference).image) == 0,
                     name + " a refused pair leaves axes and words only: " + status);
            view->setComparisonStatus ({});
            view->setSnapshot (frame (KIRIN_SPECTRUM_ACTIVE, 56192, 1.4f));
            require (differing (shoot (*view).image, preparing.image) > 500, name + " the lines return with the pair");
            ++cases;
        }
        for (const uint8_t status : { uint8_t (KIRIN_SPECTRUM_NO_PAIR), uint8_t (KIRIN_SPECTRUM_WARMING_UP),
                                      uint8_t (KIRIN_SPECTRUM_UNAVAILABLE) })
        {
            auto view = live (48000, 0.0f);
            view->setSnapshot (frame (status, 52096, 0.0f));
            require (differing (shoot (*view).image, shoot (*blank (status)).image) == 0,
                     name + " status " + juce::String (status) + " leaves no earlier line");
            ++cases;
        }
        auto stopped = live (48000, 0.0f);
        stopped->setSignalActive (false);
        auto reference = blank (KIRIN_SPECTRUM_WARMING_UP);
        reference->setSignalActive (false);
        require (differing (shoot (*stopped).image, shoot (*reference).image) == 0, name + " stopped leaves no line");
        ++cases;
    }
    return cases;
}

inline int verifyPsb (int width, const juce::String& tag)
{
    const auto make = [width]
    {
        auto view = std::make_unique<SpectrumComponent>();
        view->setSize (450, 300); view->setPresentationContext (presentation::forEditor (450, 300));
        view->setAbsoluteObservation (false); view->setSignalActive (true);
        const auto area = view->getLocalBounds().toFloat();
        click (*view, spectrum_geometry::subviewBoundsFor (spectrum_geometry::plotBoundsFor (area),
            spectrum_geometry::visualScaleFor (area)).getCentre());
        require (view->isPsbObservation(), "PSB selected with its real control");
        const auto bounds = ui_contract::spectrumPlotBounds (width, width * 2 / 3);
        view->setSize (bounds.width, bounds.height);
        view->setPresentationContext (presentation::forEditor (width, width * 2 / 3));
        return view;
    };
    KirinPsbView frame {};
    frame.status = KIRIN_SPECTRUM_ACTIVE; frame.has_data = 1; frame.is_delta = 1; frame.channels = 2;
    frame.sample_rate = 48000; frame.aperture_samples = 4800; frame.presentation_end_samples = 48000;
    for (int i = 0; i < 20; ++i) frame.shares[i] = i % 2 == 0 ? 0.02 : -0.02;
    int cases = 0;
    for (const auto block : { LoopPairingBlock::auCycle, LoopPairingBlock::auCycleShort })
    {
        auto view = make();
        view->setPsbSnapshot (frame);
        const auto before = shoot (*view);
        view->setPairingLoopBlock (block);
        auto reference = make();
        reference->setPairingLoopBlock (block);
        const auto expected = shoot (*reference);
        require (differing (before.image, expected.image) > 500, tag + " PSB draws its bars");
        require (differing (shoot (*view).image, expected.image) == 0, tag + " PSB leaves no bar behind the loop words");
        require (! view->canSharePsbDelta(), tag + " PSB shares nothing while blocked");
        view->setPairingLoopBlock (LoopPairingBlock::none);
        require (differing (shoot (*view).image, shoot (*make()).image) == 0, tag + " no earlier PSB bar returns");
        ++cases;
    }
    auto view = make();
    view->setPsbSnapshot (frame);
    const auto status = comparison_presentation::spectrumStatusText (
        KIRIN_COMPARISON_STATE_REJECTED, KIRIN_COMPARISON_REASON_PRE_BYPASSED);
    view->setComparisonStatus (status);
    auto reference = make();
    reference->setComparisonStatus (status);
    require (differing (shoot (*view).image, shoot (*reference).image) == 0, tag + " PSB leaves no bar for a refused pair");
    return cases + 1;
}

inline int verifySharp (int width, const juce::String& tag)
{
    const auto make = [width]
    {
        auto view = std::make_unique<PerceptualComponent>();
        const auto bounds = ui_contract::spectrumPlotBounds (width, width * 2 / 3);
        view->setSize (bounds.width, bounds.height);
        view->setPresentationContext (presentation::forEditor (width, width * 2 / 3));
        view->setSignalActive (true);
        return view;
    };
    const auto frame = [] (int step, uint8_t status)
    {
        KirinPerceptualView view {};
        view.status = status; view.has_data = status == KIRIN_SPECTRUM_ACTIVE ? 1 : 0;
        view.channels = 2; view.sample_rate = 48000; view.aperture_samples = 4800;
        view.presentation_end_samples = 4800 * step;
        view.pre_sharpness = 1.0; view.post_sharpness = 1.0 + 0.02 * step; view.delta_sharpness = 0.02 * step;
        return view;
    };
    const auto live = [&]
    {
        auto view = make();
        for (int step = 1; step <= 6; ++step) view->setSnapshot (frame (step, KIRIN_SPECTRUM_ACTIVE));
        return view;
    };
    const auto blank = [&]
    {
        auto view = make();
        view->setSnapshot (frame (1, KIRIN_SPECTRUM_WARMING_UP));
        return view;
    };
    int cases = 0;
    for (const auto block : { LoopPairingBlock::auCycle, LoopPairingBlock::auCycleShort })
        for (const bool stop : { false, true })
        {
            auto view = live();
            const auto before = shoot (*view);
            if (stop) view->setSignalActive (false);
            view->setPairingLoopBlock (block);
            auto reference = blank();
            if (stop) reference->setSignalActive (false);
            reference->setPairingLoopBlock (block);
            const auto expected = shoot (*reference);
            require (differing (before.image, expected.image) > 500, tag + " SHARP draws its history");
            require (differing (shoot (*view).image, expected.image) == 0, tag + " SHARP leaves no line behind the loop words");
            require (view->displayedSharp() == nullptr, tag + " SHARP shows no value while blocked");
            view->setPairingLoopBlock (LoopPairingBlock::none);
            require (view->historySizeForTest() == 0, tag + " SHARP starts its history again");
            view->setSignalActive (true);
            view->setSnapshot (frame (6, KIRIN_SPECTRUM_ACTIVE));
            require (view->displayedSharp() == nullptr, tag + " the SHARP value held during the loop is not new");
            view->setSnapshot (frame (7, KIRIN_SPECTRUM_ACTIVE));
            require (view->displayedSharp() != nullptr && view->historySizeForTest() == 1, tag + " SHARP recovers");
            ++cases;
        }
    return cases;
}
}

inline void verifyComparisonGhostUi()
{
    int cases = 0;
    for (auto language : { i18n::Language::english, i18n::Language::japanese })
        for (const int width : { 600, 900 })
        {
            const i18n::ScopedLanguage scoped (language);
            const auto tag = juce::String (width) + (language == i18n::Language::english ? "-en" : "-ja");
            cases += ghost::verifySpectrum (width, tag);
            cases += ghost::verifyPsb (width, tag);
            cases += ghost::verifySharp (width, tag);
        }
    std::cout << "Comparison ghost UI: " << cases << " state/page/size/language cases PASS\n";
}
}
