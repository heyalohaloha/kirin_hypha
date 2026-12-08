#pragma once

namespace hypha::tests
{
namespace
{
void require (bool condition, const char* expression, int line)
{
    if (condition)
        return;
    std::cerr << "Reference UI contract failed at line " << line
              << ": " << expression << '\n';
    std::exit (EXIT_FAILURE);
}

#define KIRIN_REF_REQUIRE(expression) require ((expression), #expression, __LINE__)

juce::Image render (reference_ui::Component& component)
{
    juce::Image image (juce::Image::ARGB, component.getWidth(), component.getHeight(), true);
    juce::Graphics graphics (image);
    component.paintEntireComponent (graphics, true);
    return image;
}

void writeImageIfRequested (const juce::Image& image, const char* variable)
{
    const auto path = juce::SystemStats::getEnvironmentVariable (variable, {});
    if (path.isEmpty())
        return;
    juce::FileOutputStream stream { juce::File { path } };
    KIRIN_REF_REQUIRE (stream.setPosition (0) && stream.truncate().wasOk());
    KIRIN_REF_REQUIRE (juce::PNGImageFormat().writeImageToStream (image, stream));
}

int differentPixels (const juce::Image& left, const juce::Image& right)
{
    KIRIN_REF_REQUIRE (left.getBounds() == right.getBounds());
    int different = 0;
    for (int y = 0; y < left.getHeight(); ++y)
        for (int x = 0; x < left.getWidth(); ++x)
            different += left.getPixelAt (x, y).getARGB()
                      != right.getPixelAt (x, y).getARGB();
    return different;
}

reference_ui::State readyState()
{
    reference_ui::State state;
    state.readiness = reference_ui::Readiness::ready;
    state.title = "Mix v4";
    state.sourceLabel = "WORK VERSION";
    state.status = "READY / B FOLLOWS A";
    state.alignmentLabel = "PROJECT TIMELINE";
    state.osAccess = os_access::State::ready;
    state.auditionBuffered = true;
    state.blindPhase = reference_ui::BlindPhase::available;
    state.aAvailable = true;
    state.aIntegratedLoudness = -14.0;
    state.aMaximumTruePeakDbtp = -1.8;
    state.presetId = "preset-a";
    state.checkId = "check-a";
    state.candidateId = "reference-a";
    state.cueId = "cue-a";
    state.presetName = "Mix Reference";
    state.checkLabel = "Low End";
    state.candidateName = "Mix v4";
    state.cueLabel = "Full Track";
    state.presets = { { "preset-a", "Mix Reference" }, { "preset-b", "Mastering" } };
    state.checks = { { "check-a", "Low End" }, { "check-b", "Dynamics" } };
    state.candidates = { { "reference-a", "Mix v4" }, { "reference-b", "Mix v3" } };
    state.cues = { { "cue-a", "Full Track" }, { "cue-b", "Chorus" } };
    return state;
}
}
}
