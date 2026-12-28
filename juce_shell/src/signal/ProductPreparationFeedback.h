// Included only by ProductController.cpp.
juce::String KirinHyphaProcessorBase::stoppedMeasurePreparationFeedback() const
{
    if (! messageThread() || role != Role::Post) return {};
    const auto view = [] (const juce::String& s) { return std::string_view (s.toRawUTF8(), s.getNumBytesAsUTF8()); };
    const auto reason = hypha::signal_product::stoppedAdmissionFeedbackForMode (measureModePreference(),
        view (productSnapshot.automatic.status), view (productSnapshot.signal.status));
    return juce::String::fromUTF8 (reason.data(), static_cast<int> (reason.size()));
}
