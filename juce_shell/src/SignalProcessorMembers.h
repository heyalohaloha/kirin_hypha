// Class members, included once from PluginProcessor.h.
   #if defined (KIRIN_HYPHA_U07Q)
public:
    hypha::u07q::Controller qualification;
private:
   #endif
    hypha::signal_measure::NativeCallback signalMeasureCallback;
    template <typename Sample>
    bool processSignalNative (juce::AudioBuffer<Sample>&, const hypha::HostProcessClock&) noexcept;
    std::optional<hypha::HostProcessClock> signalDoubleClock; // serial Audio Thread
    bool signalFromNativeDouble = false;
    std::uint64_t signalUserPressSequence = 0;
