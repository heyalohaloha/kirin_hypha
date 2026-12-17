// Class members, included once from PluginProcessor.h.
#if JUCE_MAC
public:
    void kirinAuHostIdentifier (juce::uint32 kind, juce::uint32 rawVersion) noexcept override
    {
        static_assert (std::atomic<juce::uint64>::is_always_lock_free);
        constexpr auto changed = juce::uint64 { 1 } << 63;
        const auto next = (static_cast<juce::uint64> (kind) << 32) | rawVersion;
        juce::uint64 first = 0;
        if (! auHostReport.compare_exchange_strong (first, next, std::memory_order_acq_rel)
            && (first & ~changed) != next)
            auHostReport.fetch_or (changed, std::memory_order_release);
    }
private:
    std::atomic<juce::uint64> auHostReport { 0 };
    juce::uint64 loggedAuHostReport = ~juce::uint64 (0);
#endif
    juce::uint64 productAuHostReport() const noexcept
    {
       #if JUCE_MAC
        return auHostReport.load (std::memory_order_acquire);
       #else
        return 0;
       #endif
    }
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
