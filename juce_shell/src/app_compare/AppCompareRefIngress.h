// Included inside RefOutput. One stamp per source packet, before decoding,
// conversion or splitting. A plain first select keeps the filter history but
// cannot turn earlier PCM into fresh evidence for a new match request.
    struct Ingress { std::uint64_t revision, choice; };
    // Producer only, right after an accepted input: dropped as too old, so it
    // renews no lease and is no evidence that the app is heard.
    bool lastInputWasLate() const noexcept { return receiver->lastSubmitWasLate(); }
    Ingress beginIngress() const noexcept
    { return {selectionRevision.load (std::memory_order_acquire), choiceRevisionForWorker()}; }

    bool input (const std::uint8_t* frame, std::size_t size, std::uint64_t nowNs) noexcept
    { return input (frame, size, nowNs, beginIngress()); }

    bool inputFirstApprovedProductFrame (std::uint64_t candidate, const std::uint8_t* bytes,
                                         std::size_t size, std::uint64_t nowNs) noexcept
    { return inputFirstApprovedProductFrame (candidate, bytes, size, nowNs, beginIngress()); }

    bool input (const std::uint8_t* frame, std::size_t size, std::uint64_t nowNs, Ingress stamp) noexcept
    {
        using namespace kirin::app_compare;
        wire::Control control;
        if (wire::decodeControl (frame, size, control) == wire::Error::none)
        {
            if (! receiver->handleControl (control)) { stop(); return false; }
            state.store (control.state, std::memory_order_release);
            if (control.state != State::audioValid)
            {
                select (false);
                gain.store (-1.0f, std::memory_order_release);
            }
            return true;
        }
        if (state.load (std::memory_order_acquire) != State::audioValid
            || ! receiver->submit (frame, size, nowNs, stamp.choice)) { stop(); return false; }
        if (! receiver->lastSubmitWasLate()) observePacket (frame, size, stamp);
        return true;
    }

    // The authenticated product worker has separately admitted the source,
    // OS consent and format. A fresh complete block, not a helper hello or an
    // arbitrary state packet, primes the audition. This never selects E.
    bool inputFirstApprovedProductFrame (std::uint64_t candidate, const std::uint8_t* bytes,
                                         std::size_t size, std::uint64_t nowNs, Ingress stamp) noexcept
    {
        if (! armedForIngress (candidate) || selected.load (std::memory_order_acquire)
            || productPrimed.load (std::memory_order_acquire)
            || state.load (std::memory_order_acquire) != State::idle)
            return false;
        if (! receiver->submit (bytes, size, nowNs, stamp.choice)) { stop(); return false; }
        state.store (State::audioValid, std::memory_order_release);
        observePacket (bytes, size, stamp);
        productPrimed.store (true, std::memory_order_release);
        return true;
    }
