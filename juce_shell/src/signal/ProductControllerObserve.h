// Message-thread admission; defined once from ProductController.cpp for both PRE and POST.
bool KirinHyphaProcessorBase::observeProductSignal (hypha::signal_product::EndpointIdentity& e,
    hypha::signal_product::RunSpec& request, bool& readingNoise, bool& cubaseGeometryOnly, const char*& reason)
{
    using namespace hypha::signal_product;
    auto& h = e.host;
    signalReadBusy = signalNameLent = false;
    // No callback to read right now is not yet a changed condition.
    const auto unread = [this] (PassiveObservation::ReadState why, const HostEvidence& at)
    {
        using State = PassiveObservation::ReadState;
        signalReadBusy = why == State::changing || why == State::noRecentCallback
            || ((why == State::gathering || why == State::formatTransition) && signalMeasureCallback.standsUntilSteady (at));
    };
    const auto now = hypha::live_compare::callbackWallNanos();
   #if JUCE_WINDOWS || JUCE_MAC
    // Arm the private passive observer before the generic fresh-read gate.
    // The first real callbacks must contribute even if the host stops
    // processing before the next service tick. Never enables any audio.
    if (wrapperType == wrapperType_VST3 && messageThread())
    {
        static const auto executable = hypha::host_identity::current().name;
        const auto* const name = executable.toRawUTF8();
        if (cubaseVst3DeviceBufferNotice (2, name) || windowsStoppedGeometryObserver (2, name)
           #if JUCE_MAC
            || studioDeviceBufferNotice (2, name)
           #endif
            )
            signalMeasureCallback.passiveBlocks.armCubaseGeometryObservation();
    }
   #endif
    if (wrapperType == wrapperType_AudioUnit)
    {
        PassiveObservation::ReadState why {};
        if (! signalMeasureCallback.passiveBlocks.read (h, now, &why))
        {
            unread (why, h);
            reason = blockedAuClock (why);
            if (role == Role::Post && why == PassiveObservation::ReadState::noRecentCallback)
                if (const auto* detail = signalProductTransientBlock()) reason = detail;
            if (role == Role::Post && why == PassiveObservation::ReadState::playing)
            {
                if (! productHost.complete()) productHost = hypha::host_identity::currentForMeasure (false);
                if (attributedLogicAu (productHost.name, productAuHostReport())) reason = "BLOCKED AU LOGIC PLAYING";
            }
            return false;
        }
        if (! writesEnabled.load()) { reason = "BLOCKED AU INITIALISING"; return false; }
    }
    else
    {
        if (! writesEnabled.load()) { reason = "BLOCKED PLUGIN INITIALISING"; return false; }
        PassiveObservation::ReadState why {};
        if (! signalMeasureCallback.passiveBlocks.read (h, now, &why))
        {
            unread (why, h);
            reason = wrapperType != wrapperType_AAX ? blockedAuClock (why)
                : why == PassiveObservation::ReadState::transport ? aaxStoppedTransportBlock
                : why == PassiveObservation::ReadState::noRecentCallback
                    ? "BLOCKED AAX NO RECENT PROCESSING" : blockedAuClock (why);
            if (role == Role::Post && (why == PassiveObservation::ReadState::noRecentCallback
                                       || why == PassiveObservation::ReadState::transport))
                if (const auto* detail = signalProductTransientBlock()) reason = detail;
            return false;
        }
    }
    e.post = role == Role::Post;
   #if JUCE_WINDOWS
    e.process = static_cast<std::uint32_t> (_getpid());
   #else
    e.process = static_cast<std::uint32_t> (getpid());
   #endif
    reason = h.wrapper == 1 ? "BLOCKED AU HOST IDENTITY" : "BLOCKED IDENTITY";
    if (! put (e.build, HYPHA_SOURCE_COMMIT ":" HYPHA_SOURCE_STATE ":" JucePlugin_VersionString)) return false;
    // Keep a live POST visible to the other pairs even without a device
    // readback. The start path re-reads its identity after the buffer proof.
    if (e.post)
    {
        const juce::ScopedTryLock guard (handleLock);
        signalReadBusy = ! guard.isLocked();
        if (! guard.isLocked() || ! hyphaHandle
            || ! readSignalIdentity (hyphaHandle, e.project, e.instance, signalReadBusy))
        {
            // In use right now: go on under the registered name, so a changed route or format still
            // ends this registration in this very tick. The name is read again after the buffer.
            const bool named = signalReadBusy && signalMeasureCallback.registeredName (e);
            signalReadBusy = signalReadBusy && ! named && signalMeasureCallback.mayAwaitName (h);
            signalNameLent = named;
            if (! named) return false;
        }
    }
    if (! productHost.complete()
       #if JUCE_WINDOWS
        && productHostRetry.due (now)
       #endif
       )
        productHost = hypha::host_identity::currentForMeasure (h.wrapper == 3);
    const bool separateAu = h.wrapper == 1 && auHelperName (productHost.name);
    const auto report = separateAu ? productAuHostReport() : 0u;
    const auto auVersion = logicAuReportVersion (report);
    if (separateAu && (! auVersion || ! hypha::host_identity::measuringAudioUnitHelper (productHost.name)))
    { reason = "BLOCKED AU SEPARATE PROCESS"; return false; }
    if (! put (h.os, productHost.osBuild) || ! put (h.arch, productHost.processArchitecture)
        || ! put (h.executable, separateAu ? juce::String ("Logic Pro") : productHost.name)
        || ! put (h.version, separateAu ? logicAuVersionText (auVersion) : productHost.exactVersion)) return false;
   #if JUCE_WINDOWS || JUCE_MAC
    // Message-thread diagnostic registration, independent of configured V1,
    // first-write permission and downstream observation. POST re-reads its
    // locally selected PRE only; compare results are not a trial request.
    const auto observeCadence = [&] (Word& stamp) {
        CadenceDiscoveryV2 x {};
        if (! messageThread() || h.wrapper!=2) return std::pair{false,false};
        if (! signalMeasureCallback.passiveBlocks.mightHaveMeasuredStoppedCadence (h, stamp))
        {
            signalMeasureCallback.clearStoppedCadence();
            return std::pair{false,false};
        }
        if (! *e.project)
        {
            const juce::ScopedTryLock guard(handleLock);
            bool busy = false;
            if (! guard.isLocked() || ! hyphaHandle || ! readSignalIdentity (hyphaHandle, e.project, e.instance, busy))
                return std::pair{false,false};
        }
        std::memcpy(x.address.project,e.project,sizeof(x.address.project));
        std::memcpy(x.address.instance,e.instance,sizeof(x.address.instance));
        if (! put (x.identity,juce::String::fromUTF8(e.build))) return std::pair{false,false};
        if (e.post)
        {
            hypha::local_blind::ExactPairBinding selected;
            if (! localBlindPairBinding(selected) || ! put(x.selected.project,juce::String(selected.projectHash))
                || ! put(x.selected.instance,juce::String(selected.preInstanceId))) return std::pair{false,false};
        }
        // A control-side pair/identity lookup may have taken long enough for
        // a callback to arrive or an older stopped window to expire. Use this
        // post-lookup time for both the receipt and the subsequent stage view.
        stamp = hypha::live_compare::callbackWallNanos();
        if (! signalMeasureCallback.passiveBlocks.readMeasuredStoppedCadence(h,stamp,x.blocks,&x.position))
        {
            signalMeasureCallback.clearStoppedCadence();
            return std::pair{false,false};
        }
        x.prepare=h.prepare; x.epoch=h.clockEpoch; x.pid=e.process; x.rate=h.rate;
        x.channels=h.channels; x.precision=h.precision; x.post=e.post;
        return std::pair{true,signalMeasureCallback.observeStoppedCadence(x,stamp).has_value()};
    };
   #endif
    // A host whose plug-in API cannot report its device buffer: the user's
    // confirmed choice, bound to this preparation of PRE and POST. Never a
    // callback size; Logic AU, REAPER VST3 and Mac Pro Tools are not eligible.
    std::uint64_t confirmedIdentity {};
    const auto confirmedFrames = separateAu ? 0u : confirmedDeviceBuffer (h, e, confirmedIdentity);
    reason = "BLOCKED BUFFER";
   #if JUCE_MAC
    // Logic AU and native Pro Tools read the device buffer through macOS 14.2
    // API (signal/HostBuffer.cpp). On an older macOS, never ask for a buffer change.
    if (__builtin_available (macOS 14.2, *)) {}
    else if ((h.wrapper == 1 && logicAuName (juce::String::fromUTF8 (h.executable)))
             || (h.wrapper == 3 && juce::String::fromUTF8 (h.executable) == "Pro Tools")) reason = "BLOCKED OS";
   #endif
   #if JUCE_WINDOWS
    if (isCubaseStoppedRenderHost (h) && ! confirmedFrames)
    {
        signalMeasureCallback.passiveBlocks.armCubaseGeometryObservation();
        ObservedStoppedGeometryV1 geometry {};
        if (! signalMeasureCallback.passiveBlocks.readCubaseGeometry (h, e.process,
                hypha::live_compare::callbackWallNanos(), geometry))
        {
            // Relative callback timing proves receipt, not a shared native clock.
            reason = cubaseGeometryWaitReason (h.clockSource == 1);
            return false;
        }
        {
            reason = cubaseObservationBlock (true, false, false);
            const juce::ScopedTryLock guard (handleLock);
            if (! guard.isLocked()) reason = "BLOCKED CUBASE READING PAIR";
            const bool read = rereadSignalIdentity (guard.isLocked() ? hyphaHandle : nullptr, guard.isLocked(), e, signalReadBusy);
            signalNameLent = stillLent (signalNameLent, read, e);
            if (! read) return false;
        }
        const auto staged = stageCubaseGeometryRegistration (e, geometry);
        cubaseGeometryOnly = staged.has_value();
        reason = cubaseObservationBlock (true, true, cubaseGeometryOnly);
        if (cubaseGeometryOnly)
        {
            admission_diag::reject ("CUBASE_GEOMETRY_ONLY");
        }
        auto cadenceNow = hypha::live_compare::callbackWallNanos();
        const auto cadence=observeCadence(cadenceNow);
        observeStoppedPlanEntryV2 (controller_plan::StoppedPilotHost::cubaseWin, cadenceNow, cadence.first,cadence.second);
        // Local typed registration candidate only. Do not feed the
        // configured-buffer ABI or mint a pair clock from one side.
        return false;
    }
   #endif
   #if JUCE_MAC
    if (cubaseVst3DeviceBufferNotice (h.wrapper, h.executable))
    {
        ObservedStoppedGeometryV1 geometry {};
        // Withhold this on prefetch/unknown/offline or a missing native clock.
        // This feeds the existing diagnostic observation only. The Mac HAL
        // readback and the product buffer/quiet/ordered-pair gates stay separate.
        cubaseGeometryOnly = signalMeasureCallback.passiveBlocks.readCubaseGeometry (
            h, e.process, hypha::live_compare::callbackWallNanos(), geometry);
    }
   #endif
    auto buffer = readHostBuffer (h, nativeHostContext.reaper, separateAu);
    if (! buffer.valid && confirmedFrames)
        buffer = { confirmedFrames, confirmedIdentity, h.prepare, hypha::live_compare::callbackWallNanos(),
                   BufferSource::userConfirmed, true };
    const auto afterBuffer = hypha::live_compare::callbackWallNanos();
    if (! freshConfiguredBuffer (buffer, h.prepare, afterBuffer, h.deviceIdentity)
        || (separateAu && report != productAuHostReport()))
    {
       #if JUCE_WINDOWS
        if (windowsStoppedGeometryObserver (h.wrapper, h.executable))
        {
            ObservedStoppedGeometryV1 local {};
            // This is an actual native, realtime observation for this endpoint.
            // It cannot supply a peer, an independent offset/quiet proof, or
            // the configured I/O buffer for ABI v1. Do not register/start here.
            if (signalMeasureCallback.passiveBlocks.readCubaseGeometry (h, e.process, afterBuffer, local))
            {
                admission_diag::observeLocalStoppedVst3Geometry();
                const auto variant = sonarDeviceBufferNotice (h.wrapper, h.executable)
                    ? controller_plan::StoppedPilotHost::sonarWin : controller_plan::StoppedPilotHost::studioWin;
                // This product callback has only local geometry. Its missing
                // pair/quiet/press evidence keeps the prospective V2 lane waiting.
                auto cadenceNow = hypha::live_compare::callbackWallNanos();
                const auto cadence=observeCadence(cadenceNow);
                observeStoppedPlanEntryV2 (variant, cadenceNow, cadence.first,cadence.second);
            }
        }
       #endif
       #if JUCE_MAC
        bool currentLocalHal = false;
        // Named, same-process physical output only. A separated AU helper,
        // default device, or no current preparation yields no observation.
        const auto* localFamily = ! separateAu
            ? macStoppedObservationFamily (h.wrapper, juce::String::fromUTF8 (h.executable)) : nullptr;
        if (localFamily)
        {
            const auto candidate = localMacSignalDiagnostic.sample (
                {e.process, h.prepare, h.deviceIdentity, h.wrapper, static_cast<double> (h.rate)},
                hypha::live_compare::callbackWallNanos(), [&h] { return readMacDeviceBufferCandidate (h); });
            const auto afterLocalHal = hypha::live_compare::callbackWallNanos();
            currentLocalHal = currentMacBufferCandidate (candidate, h.prepare, afterLocalHal);
            admission_diag::observeLocalMacStoppedDevice (localFamily, currentLocalHal);
            // HAL can take long enough to stale a stopped window. One
            // post-HAL control timestamp binds both the read and its review.
            auto cadenceNow = hypha::live_compare::callbackWallNanos();
            const auto cadence=h.wrapper==2 ? observeCadence(cadenceNow) : std::pair{false,false};
            observeStoppedMacPlanEntryV2 (localFamily, cadenceNow, cadence.first,cadence.second);
        }
       #endif
        if (separateAu) reason = report != productAuHostReport() ? "BLOCKED AU SEPARATE PROCESS"
            : std::strcmp (reason, "BLOCKED BUFFER") == 0 ? "BLOCKED AU LOGIC BUFFER" : reason;
        else if (reaperVst3DisplayName (h.wrapper, juce::String::fromUTF8 (h.executable)))
            reason = "BLOCKED REAPER DEVICE BUFFER";
        else if (reaperAuDeviceBufferNotice (h.wrapper, h.executable))
            reason = "BLOCKED REAPER AU DEVICE SOURCE";
        else if (studioDeviceBufferNotice (h.wrapper, h.executable))
        {
            reason = "BLOCKED STUDIO PRO DEVICE BUFFER";
           #if JUCE_MAC
            if (currentLocalHal)
                reason = "BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY";
           #endif
        }
        else if (cubaseVst3DeviceBufferNotice (h.wrapper, h.executable))
        {
            reason = "BLOCKED CUBASE DEVICE BUFFER";
           #if JUCE_MAC
            // Positive per-process hardware evidence helps explain the block but
            // never establishes ASIO-Guard scheduling or a paired callback.
            if (currentLocalHal)
                reason = "BLOCKED CUBASE MAC OUTPUT ONLY";
           #endif
        }
       #if JUCE_WINDOWS
        else if (sonarDeviceBufferNotice (h.wrapper, h.executable))
            reason = "BLOCKED SONAR DEVICE BUFFER";
       #endif
        else if (isWindowsVst3WithoutDeviceBufferReadback (h)) reason = "BLOCKED BUFFER SOURCE";
        else if (isWindowsProToolsAaxWithoutDeviceBufferReadback (h)) reason = "BLOCKED AAX PLAYBACK ENGINE";
       #if JUCE_MAC
        else if (h.wrapper == 3 && std::strcmp (h.executable, "Pro Tools") == 0
                 && std::strcmp (reason, "BLOCKED BUFFER") == 0)
            reason = "BLOCKED AAX MAC OUTPUT BUFFER";
       #endif
        // Name and buffer both unread in one tick: nothing is known to have changed. Only a master,
        // whose route was not confirmed either, goes on at once.
        signalReadBusy = busyWithoutBuffer (signalReadBusy, signalNameLent, signalMeasureCallback.mayAwaitName (h));
        return false;
    }
    // Re-read the coherent stopped observation after the host reader ran.
    // A topology/format/transport transition is not the old stopped session.
    HostEvidence rebound {};
    PassiveObservation::ReadState reboundWhy {};
    // The route is already read here: a changed one is not waited for.
    auto seen = e;
    seen.host.buffer = buffer.frames; seen.host.deviceIdentity = buffer.deviceIdentity;
    seen.route = buffer.route; seen.topology = buffer.topology;
    const bool stands = signalMeasureCallback.standsButForName (seen);
    if (! signalMeasureCallback.passiveBlocks.read (rebound, afterBuffer, &reboundWhy))
    {
        unread (reboundWhy, rebound);
        signalReadBusy = signalReadBusy && stands;
        reason = h.wrapper == 3 && reboundWhy == PassiveObservation::ReadState::transport
            ? aaxStoppedTransportBlock : h.wrapper == 3 && reboundWhy == PassiveObservation::ReadState::noRecentCallback
            ? "BLOCKED AAX NO RECENT PROCESSING" : blockedAuClock (reboundWhy);
        return false;
    }
    if (! sameStoppedProcessingShape (h, rebound))
    {
        signalReadBusy = stands && signalMeasureCallback.standsUntilSteady (rebound); // read whole on the next tick
        reason = "BLOCKED NATIVE FORMAT CHANGED";
        return false;
    }
    h.buffer = buffer.frames;
    h.deviceIdentity = buffer.deviceIdentity;
    e.route = buffer.route; e.topology = buffer.topology;
    autoShapeNow = { h.deviceIdentity, static_cast<std::uint32_t> (e.route), autoShapeNow.wired }; // wired: read below
    reason = "BLOCKED IDENTITY";
    {
        const juce::ScopedTryLock guard (handleLock);
        const bool read = rereadSignalIdentity (guard.isLocked() ? hyphaHandle : nullptr, guard.isLocked(), e, signalReadBusy);
        signalReadBusy = signalReadBusy && signalMeasureCallback.standsButForName (e);
        signalNameLent = stillLent (signalNameLent, read, e);
        if (! read) return false;
    }
    signalMeasureCallback.observedHostAt (buffer.observedAtNs);
    // A separate master-track observer never creates another measurement request.
    if (! e.post || e.route == 2) return true;
    const auto mode = measureModePreference();
    if (mode != 0 && mode != 2) return false;
    reason = "BLOCKED PAIR";
    hypha::local_blind::ExactPairBinding binding;
    // request.project identifies the chosen PRE. Keep e.project as
    // the independent local endpoint identity for registry retirement.
    if (! localBlindPairBinding (binding) || ! put (request.project, juce::String (binding.projectHash))
        || ! put (request.preId, juce::String (binding.preInstanceId))) return false;
    // One press is possible only when this track is the one way out of the chosen PRE's sound.
    if (e.route == 1)
        e.wired = nativeHostContext.reaper.soleWayOut (juce::String (binding.preInstanceId), e.topology, h.prepare, binding.generation) ? 1 : 0;
    autoShapeNow.wired = e.wired;
    request.pair = binding.generation;
    request.revision = productRevision;
    request.automatic = mode == 0;
    if (request.automatic) request.program.purpose = autoPlanPreference() | ((autoRequested = autoContinues() ? autoContinuable : 0) ? 2u : 0u); // list, continue
    request.plan = productRevision;
    // AUTO includes the full 0 dBFS grid; authorization still starts at
    // the 200 ms -60 dBFS witness and never skips an intermediate level.
    request.peakCentidB = request.automatic ? 0 : -1800;
    auto& signalPlan = productSnapshot.signal;
    if (signalPlan.plans.empty() || signalPlan.plans.front().sampleRate != h.rate
        || signalPlan.plans.front().buffer != h.buffer
        || signalPlan.plans.front().measuredChannels != h.channels // a mono answer is not a stereo one
        || signalPlan.plans.front().host != juce::String::fromUTF8 (h.executable))
    {
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        signalPlan.standaloneReceipt = 0, signalPlan.receiptWords.clear();
        signalFileRevision = 0;
       #endif
        signalPlan.plans = { controller_plan::offeredPlan (h, false), controller_plan::offeredPlan (h, true) };
        productPlan = signalPlan.plans.front();
        signalPlan.selection = *productPlan;
        signalPlan.resetForFormat();
        signalPlan.status.clear();
        signalPlan.results.clear();
        productSnapshot.automatic.revision = ++productSnapshotRevision;
    }
    reason = "BLOCKED PLAN";
    readingNoise = mode == 2 && productPlan && isNoiseResult (*productPlan);
    if (mode == 2 && (! productPlan || ! controller_plan::describe (*productPlan, h, request, reason))) return false;
    return true;
}
