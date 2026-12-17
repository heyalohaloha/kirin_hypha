// Class members, included once from PluginProcessor.h.
   #if defined (KIRIN_HYPHA_U07Q)
public:
    hypha::u07q::Controller qualification;
private:
    hypha::signal_measure::NativeCallback signalMeasureCallback;
   #else
public:
    bool requestProductMeasurement (const hypha::measure_face::ProductRequest&);
    void prepareProductPlan (const hypha::measure_face::SignalSelection&);
    bool readProductSnapshots (hypha::measure_face::AutoSnapshot&, hypha::measure_face::SignalSnapshot&);
private:
    void serviceProductSignal();
    hypha::signal_product::ProductEndpoint signalMeasureCallback;
    hypha::signal_product::ResultSnapshot productSnapshot;
    std::optional<hypha::measure_face::SignalSelection> productPlan;
    std::uint64_t productRevision = 1, productSnapshotRevision = 1, productReadRevision = 0, productRequested = 0;
    hypha::host_identity::MeasureIdentity productHost;
   #endif
    template <typename Sample>
    bool processSignalNative (juce::AudioBuffer<Sample>&, const hypha::HostProcessClock&) noexcept;
    std::optional<hypha::HostProcessClock> signalDoubleClock; // serial Audio Thread
    bool signalFromNativeDouble = false;
    std::uint64_t signalUserPressSequence = 0;
