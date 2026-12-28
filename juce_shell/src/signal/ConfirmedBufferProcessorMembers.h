// Included in the public section of the processor class. Message thread only.
// The user's device-buffer confirmation for a host without its own readback.
    struct DeviceBufferMenu {
        bool eligible {};
        std::uint32_t confirmed {}, remembered {}, delivered {}; // delivered: blocks arriving now
        hypha::signal_product::confirmed_buffer::Offered offered {}; // items beyond the list, fixed when built
        hypha::signal_product::confirmed_buffer::OfferScope scope {};
    };
    DeviceBufferMenu deviceBufferMenu() noexcept;
    bool confirmDeviceBuffer (std::uint32_t frames, const DeviceBufferMenu& offer) noexcept;
    // The question the last refused choice left open, if it was one.
    hypha::signal_product::confirmed_buffer::Doubt deviceBufferDoubt() const noexcept { return bufferDoubt; }
    // Project memory to preselect the last choice. Never a confirmation.
    void rememberDeviceBuffer (std::uint32_t frames) noexcept
    {
        rememberedDeviceBuffer.store (hypha::signal_product::confirmed_buffer::sized (frames) ? frames : 0);
    }
    std::uint32_t rememberedDeviceBufferForState() const noexcept { return rememberedDeviceBuffer.load(); }
private:
    std::uint32_t confirmedDeviceBuffer (const hypha::signal_product::HostEvidence&,
                                         hypha::signal_product::EndpointIdentity&, std::uint64_t& identity) noexcept;
    bool confirmedBufferRequest (hypha::signal_product::confirmed_buffer::Request&,
                                 const hypha::signal_product::HostEvidence&, hypha::signal_product::EndpointIdentity&) noexcept;
    std::uint8_t productWrapperCode() const noexcept
    {
        return wrapperType == wrapperType_AudioUnit ? 1 : wrapperType == wrapperType_VST3 ? 2
             : wrapperType == wrapperType_AAX ? 3 : 0;
    }
    std::atomic<std::uint32_t> rememberedDeviceBuffer {};
    hypha::signal_product::confirmed_buffer::Doubt bufferDoubt; // message thread only
public:
   #if ! defined (KIRIN_HYPHA_U07Q)
    // POST is muted and waits for the user (HyphaSignalMuteNotice.h). Message thread.
    bool signalMuteWaiting() noexcept { return signalMeasureCallback.awaitsUserRelease(); }
    bool signalMuteEndsOnPlay() const noexcept { return signalMeasureCallback.endsOnPlay(); }
    bool signalOutputMuted() const noexcept { return ! signalMeasureCallback.postOutputReturned(); }
    bool releaseSignalMute() noexcept
    {
        return handleSignalUserAction (hypha::signal_measure::NativeCallback::UserAction::releaseQuietTail, signalUserGeneration());
    }
   #else
    bool signalMuteWaiting() noexcept { return false; }
    bool signalMuteEndsOnPlay() const noexcept { return false; }
    bool signalOutputMuted() const noexcept { return false; }
    bool releaseSignalMute() noexcept { return false; }
   #endif
