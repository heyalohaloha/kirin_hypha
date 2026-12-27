// Included inside RefOutput. Every change of the sound POST plays (A to App, App to A, one App to
// another) is a 5 ms crossfade. renderApp() writes the App; what follows here brings A back.
// Once the App is heard, a block its sound did not reach in time is silence and never A: what plays is the side
// that is shown as chosen. A returns with a press, with TRACK, with the end of the comparison, and at once for
// everything allowed() refuses (offline, recording, bypass, another audition). After such a pause the choice still
// stands, and so does this rule: soundedChoice outlives every buffer, filter and fade here.
public:
    // True while the App still owes A its crossfade, even after the route stopped being armed.
    bool switching() const noexcept { return owesFade.load (std::memory_order_acquire); }
    // The newest block was that silence. Display only.
    bool outputSilenced() const noexcept { return playsSilence.load (std::memory_order_acquire); }
    // Audio thread. A block of the App could not be played: silence takes its place while the App stays chosen.
    bool silentInstead() const noexcept
    {
        return armed() && canRender() && selected.load (std::memory_order_acquire) && ! pendingTrackReturn()
            && soundedChoice.load (std::memory_order_acquire) == selectionRevision.load (std::memory_order_acquire)
            && gain.load (std::memory_order_acquire) > 0.f && state.load (std::memory_order_acquire) == State::audioValid;
    }

    // Called at the REF output point AFTER A measurement and observation. A block without App or
    // crossfade leaves the incoming planar buffer wholly untouched.
    // "clock" is read again at each decision: a callback held up between them
    // must not output or measure sound that has become too old meanwhile.
    template<class Clock, class BeforeOutput>
    bool render (float* const* out, int channels, int frames, double hostRate,
                 Clock clock, Callback callback, BeforeOutput beforeOutput,
                 std::uint64_t* writtenAudibleEpoch = nullptr, NativeWrite* native = nullptr) noexcept
    {
        if (native) *native = {};
        if (writtenAudibleEpoch) *writtenAudibleEpoch = 0;
        if (! armed() && ! switching()) return false;
        const bool chosen = staysChosen (hostRate, callback);
        const EndpointAccess access (endpointBusy);
        if (! access.owns) // no lock or wait on the audio thread
        {
            if (! chosen || out == nullptr || frames < 1 || channels < 1 || channels > 2) return false;
            for (int ch = 0; ch < channels; ++ch) if (out[ch] == nullptr) return false;
            beforeOutput();
            silence (out, frames, channels);
            if (native) native->fromSilence = true;
            cutRequested.store (Cut::toSilence, std::memory_order_release);
            playsSilence.store (true, std::memory_order_release);
            return true;
        }
        if (const auto cut = cutRequested.exchange (Cut::none, std::memory_order_acq_rel); cut != Cut::none)
        {
            cutApp();
            silenced = chosen && cut == Cut::toSilence;
        }
        unsent = 0;
        const bool app = armed() && renderApp (out, channels, frames, hostRate, clock, callback,
                                               beforeOutput, writtenAudibleEpoch, native);
        if (frames == 0) return app;
        // Offline, recording, bypass, another audition, a track, another format or protected
        // sound: A is handed over untouched at once.
        bool mayFade = frames > 0 && frames <= RefBlockReader::maxFrames && out != nullptr
            && allowed (callback) && callback.twoMix && callback.formatGeneration == liveFormat
            && hostRate == liveRate && channels == liveChannels
            && receiver->invalidReason() != kirin::app_compare::Invalid::protectedAudio;
        for (int ch = 0; mayFade && ch < channels; ++ch) mayFade = out[ch] != nullptr;
        bool faded = false;
        if (! mayFade)
        {
            if (! app)
            {
                cutApp();
                // Larger or wider than the App can be written: the chosen side is still the App.
                bool whole = chosen && silentInstead() && out != nullptr && channels > 0
                    && receiver->invalidReason() != kirin::app_compare::Invalid::protectedAudio;
                for (int ch = 0; whole && ch < channels; ++ch) whole = out[ch] != nullptr;
                if (whole)
                {
                    beforeOutput();
                    silence (out, frames, channels);
                    silenced = faded = true;
                    if (native) native->fromSilence = true;
                }
            }
        }
        else
        {
            const bool afterDaw = ! appLive && ! silenced && ! fade.pending();
            if (! app && appLive) leaveApp (unsent);
            if (! app && chosen && silentInstead()) // looked at again: a press may have come during this block
            {
                beforeOutput();
                if (afterDaw) fade.fromDaw (out, frames, monitor.delaySamples(), channels);
                silence (out, frames, channels); // the App's last 5 ms fade into it below
                silenced = faded = true;
                if (native) native->fromSilence = true;
            }
            else if (! app && silenced)
            {
                fade.fromSilence (monitor.delaySamples(), liveChannels); // A comes up again
                silenced = false;
            }
            if (fade.pending())
            {
                if (! app && ! faded) beforeOutput();
                fade.apply (out, frames);
                faded = true;
            }
        }
        owesFade.store (appLive || silenced || fade.pending(), std::memory_order_release);
        // An App that sends silence of its own is no sign of the DAW either.
        const bool quietApp = app && liveShare >= 1 && quietFrames >= static_cast<unsigned> (frames);
        // Nor is an App still coming up from silence: nothing of the DAW is heard under it.
        playsSilence.store (silenced || quietApp, std::memory_order_release);
        return app || faded;
    }

private:
    struct EndpointAccess
    {
        explicit EndpointAccess (std::atomic<bool>& state) noexcept
            : busy (state), owns (! busy.exchange (true, std::memory_order_acquire)) {}
        ~EndpointAccess() { if (owns) busy.store (false, std::memory_order_release); }
        EndpointAccess (const EndpointAccess&) = delete;
        EndpointAccess& operator= (const EndpointAccess&) = delete;
        std::atomic<bool>& busy;
        const bool owns;
    };

    // Audio thread. The App is still what the user chose, and it was heard since that choice.
    bool staysChosen (double hostRate, const Callback& callback) const noexcept
    { return silentInstead() && allowed (callback) && preparedFor (callback.formatGeneration) && hostRate == rate; }
    static void silence (float* const* out, int frames, int channels) noexcept
    { for (int ch = 0; ch < channels; ++ch) std::fill_n (out[ch], frames, 0.f); }

    // Endpoint owner only.
    void leaveApp (int unwritten = 0) noexcept
    {
        fade.start (monitor, liveChannels, liveShare, unwritten);
        appLive = false;
    }
    void cutApp() noexcept
    {
        fade.clear();
        if (appLive) monitor.discontinuePcm();
        appLive = silenced = false;
        owesFade.store (false, std::memory_order_release);
        playsSilence.store (false, std::memory_order_release);
    }
    AppSwitchFade fade;
    bool appLive = false;    // the monitor holds the continuation of what was last written
    bool silenced = false;   // the App is chosen and has nothing to play: silence is what A or the App returns from
    double liveShare = 0, liveRate = 0;
    std::uint64_t liveFormat = 0;
    int liveChannels = 0, unsent = 0;
    enum class Cut : unsigned char { none, toDaw, toSilence }; // what played instead of the block that was refused
    std::atomic<std::uint64_t> soundedChoice { 0 }; // the selection revision whose App has really reached the output
    std::atomic<bool> owesFade { false }, playsSilence { false };
    std::atomic<Cut> cutRequested { Cut::none };
