#pragma once

// Uses production state serialization, the real offscreen editor and its real
// refresh method. The fixture checks the FREQ-specific Δ gate; it does not
// claim a live PRE/POST audio comparison or read a user's preset.
namespace hypha::tests::audit_freq_restore
{
struct DomainMember
{
    using Type = void (KirinHyphaEditor::*) (observatory::Domain);
    friend Type access (DomainMember);
};
struct RefreshMember
{
    using Type = bool (KirinHyphaEditor::*) (bool, int, bool, bool, bool, bool, int);
    friend Type access (RefreshMember);
};
struct ViewMember
{
    using Type = observatory::View KirinHyphaEditor::*;
    friend Type access (ViewMember);
};
struct FreqMember
{
    using Type = SpectrumComponent KirinHyphaEditor::*;
    friend Type access (FreqMember);
};
template<class Tag, typename Tag::Type Member>
struct MemberAccess { friend typename Tag::Type access (Tag) { return Member; } };
template struct MemberAccess<DomainMember, &KirinHyphaEditor::setObservatoryDomain>;
template struct MemberAccess<RefreshMember, &KirinHyphaEditor::refreshAnalysisViews>;
template struct MemberAccess<ViewMember, &KirinHyphaEditor::observatoryView>;
template struct MemberAccess<FreqMember, &KirinHyphaEditor::spectrumView>;

inline bool verify()
{
    using Processor = KirinHyphaProcessorBase;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    Processor processor (Processor::Role::Post);
    auto layout = processor.getBusesLayout();
    layout.inputBuses.set (0, juce::AudioChannelSet::stereo());
    layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
    if (! processor.setBusesLayout (layout)) return false;
    processor.setRateAndBufferSizeDetails (48000.0, 512);
    prepareFixtureProcessor (processor, 48000, 512);
    processor.setMeterContextPreference (meter_context::MeterContext::trackStem, false);
    std::unique_ptr<juce::AudioProcessorEditor> editorOwner (makeAutomaticPairEditor (processor));
    auto* editor = dynamic_cast<KirinHyphaEditor*> (editorOwner.get());
    if (! editor) return false;
    editor->addToDesktop (0);
    editor->setVisible (true);
    (editor->*access (DomainMember {})) (observatory::Domain::frequency);
    auto& view = editor->*access (ViewMember {});
    auto& freq = editor->*access (FreqMember {});
    const auto refresh = [&]
    {
        return (editor->*access (RefreshMember {})) (true, KIRIN_SIGNAL_STATE_ACTIVE,
                                                   false, false, false, false, 0);
    };
    if (! refresh() || freq.isPsbObservation() || ! view.deltaTargetEnabledForTest()
        || processor.spectrumDisplaySelection() != KIRIN_SPECTRUM_CHANNEL_LR)
    { std::cerr << "FAIL: expected open TRACK FREQ L/R editor before saving\n"; return false; }

    juce::MemoryBlock preset;
    processor.getStateInformation (preset);
    if (!freq.onChannelModeChange || !freq.onChannelModeChange (KIRIN_SPECTRUM_SELECTION_MID_SIDE)
        || !refresh() || view.deltaTargetEnabledForTest()
        || processor.spectrumDisplaySelection() != KIRIN_SPECTRUM_SELECTION_MID_SIDE)
    { std::cerr << "FAIL: M/S must disable the FREQ Delta gate before restoration\n"; return false; }

    processor.setStateInformation (preset.getData(), static_cast<int> (preset.getSize()));
    if (processor.spectrumDisplaySelection() != KIRIN_SPECTRUM_CHANNEL_LR || ! refresh()
        || ! view.deltaTargetEnabledForTest() || freq.isMidSideObservation())
    { std::cerr << "FAIL: restoring L/R must re-enable the FREQ Delta gate in the same editor\n"; return false; }

    std::cout << "PASS: restore TRACK FREQ L/R while editor remains open; M/S Delta gate restored\n";
    return true;
}
}
