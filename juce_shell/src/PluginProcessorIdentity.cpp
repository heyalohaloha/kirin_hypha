#include "PluginProcessor.h"
#include "kirin_hypha_identity_v2.h"
#include "kirin_hypha_watch_metadata.h"
#include "HyphaUiPreferences.h"
#include "HyphaSavedStateWait.h"
#include "HostExecutableIdentity.h"

#if JUCE_MAC && defined (KIRIN_HYPHA_WATCH_REQUEST_V1)
extern "C" __attribute__((visibility("hidden"))) std::uint8_t kirin_hypha_private_confirm_current_watch (
    KirinHypha*, std::uint64_t id, std::uint64_t ticket);
#endif

void KirinHyphaProcessorBase::enableWritesNow()
{
    // B-070 + Logic stopped-state fix: message-thread one-shot. Applies the FFI contract order create -> set_license
    // (done in prepareToPlay) -> set_identity -> enable_*_writes. processBlock still takes the
    // fast path; when the host is stopped, prepareToPlay enables after a short state-restore grace
    // period so PRE/POST discovery does not depend on audible playback.
    const juce::ScopedTryLock services (formatServicesLock);
    if (! services.isLocked()) return; // a prepare is under way; the timer asks again
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr || writesEnabled.load (std::memory_order_acquire))
        return;

    // set_identity BEFORE enable: empty keys -> the FFI generates fresh UUIDs and writes
    // them back; restored keys -> reused. A set_identity after enable would not propagate
    // (the io_thread snapshots identity at enable), hence this single ordered point.
    kirin_hypha_set_identity (hyphaHandle,
                              persistInstanceId.toRawUTF8(),
                              persistProjectUuid.toRawUTF8(),
                              persistDawSessionUuid.toRawUTF8(),
                              persistName.toRawUTF8());

    publishWatchTrackUnderHandleLock(); // restore metadata on replacement engine, never restore to a chunk
    publishWatchWindowUnderHandleLock();
    kirin_hypha_watch_set_measurement (hyphaHandle,
        hypha::meter_context::watchContextCode (meterContextPreference()));

    // Role selects the plugin_data role: PRE (Watch pre.json + Record) vs POST (post.json
    // Δ via select_target_pre). enable_pre_writes / enable_post_writes are mutually
    // exclusive and idempotent in the FFI.
    if (role == Role::Post)
    {
        kirin_hypha_enable_post_writes (hyphaHandle);
    }
    else
    {
        kirin_hypha_enable_pre_writes (hyphaHandle);
    }

    // Read back the final (restored or freshly generated) identity so getStateInformation
    // persists it across DAW save/load.
    KirinIdentityV2 id {};
    if (! kirin_hypha_get_identity_v2 (hyphaHandle, &id))
        return; // No complete, claimed identity: do not publish shell transports.
    const auto resolvedInstance = juce::String::fromUTF8 (id.instance_id);
    if (resolvedInstance.isEmpty())
        return; // Identity IO failed: do not publish an unclaimed Watch/live transport.
    if (role == Role::Post && persistInstanceId.isNotEmpty()
        && persistInstanceId != resolvedInstance)
    {
        persistPairName.clear();
        persistPairProjectHash.clear();
        persistPairInstanceId.clear();
    }
    persistInstanceId     = juce::String::fromUTF8 (id.instance_id);
    persistProjectUuid    = juce::String::fromUTF8 (id.project_uuid);
    persistDawSessionUuid = juce::String::fromUTF8 (id.daw_session_uuid);
    persistName           = juce::String::fromUTF8 (id.name);

    if (role == Role::Post)
        restorePersistedPairUnderHandleLock();

    configureWorkTransports();
    configureReferenceAudition();

    writesEnabled.store (true, std::memory_order_release);
    analysisApplication.engineReady();
    serviceRequestedAnalysisUnderHandleLock();
    startPreparedFormatServices();
}

bool KirinHyphaProcessorBase::savedStateMayStillArrive()
{
    if (wrapperType != wrapperType_AudioUnit) return false;
    // The host may restore on another thread. While it reads the state, the saved ID is not in place yet.
    const bool seen = stateInformationSeen.load (std::memory_order_acquire);
    const juce::ScopedTryLock pairLock (automaticPair.lock);
    if (! pairLock.isLocked() || liveCompare.authority.restoring()) return true;
    // A state that has arrived, or an ID this processor already holds, decides at once.
    if (seen || persistInstanceId.isNotEmpty()) return false;
    if (isolatedAudioUnit < 0)
        isolatedAudioUnit = hypha::host_identity::audioUnitHelper (hypha::host_identity::current().name) ? 1 : 0;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (savedStateWaitSinceMs <= 0.0) savedStateWaitSinceMs = now;
    if (savedStateWindowSinceMs <= 0.0 && getActiveEditor() != nullptr) savedStateWindowSinceMs = now;
    return ! hypha::saved_state_wait::over ({ isolatedAudioUnit == 1, now - savedStateWaitSinceMs,
        savedStateWindowSinceMs > 0.0 ? now - savedStateWindowSinceMs : -1.0, activelyProcessingPlayback() });
}

void KirinHyphaProcessorBase::publishWatchTrackUnderHandleLock()
{
    if (hyphaHandle == nullptr)
        return;
    const auto* utf8 = reinterpret_cast<const std::uint8_t*> (hostTrackDisplayName.toRawUTF8());
    kirin_hypha_watch_set_track (hyphaHandle, utf8, hostTrackDisplayName.getNumBytesAsUTF8());
}

void KirinHyphaProcessorBase::publishWatchWindowUnderHandleLock()
{
    if (hyphaHandle == nullptr)
        return;
    const auto latest = watchWindows.latest();
    const auto& code = latest.codes;
   #if JUCE_MAC && defined (KIRIN_HYPHA_WATCH_REQUEST_V1)
    const auto id = watchWindows.selectedId();
    if (id != 0) kirin_hypha_watch_bind_request_window (hyphaHandle, id,
        !latest.blind && code != hypha::watch::ViewCodes {} ? latest.opened : 0);
   #endif
    kirin_hypha_watch_set_link_window (hyphaHandle, latest.opened, latest.touched,
                                      code[0], code[1], code[2], code[3],
                                      static_cast<std::uint8_t> (latest.cause), latest.blind ? 1 : 0);
}

void KirinHyphaProcessorBase::setWatchWindow (
    std::uint64_t& id, bool showing, hypha::watch::ViewCodes codes, hypha::watch::Cause cause, bool blind)
{
    bool changed = false;
    const auto priorWindow = watchWindows.selectedId();
    if (!showing)
    {
        if (id == 0)
            return;
       #if JUCE_MAC && defined (KIRIN_HYPHA_WATCH_REQUEST_V1)
        { const juce::ScopedLock sl (handleLock);
          if (hyphaHandle != nullptr) kirin_hypha_watch_bind_request_window (hyphaHandle, id, 0); }
       #endif
        changed = watchWindows.close (id);
        id = 0;
    }
    else if (id == 0)
    {
        const auto now = juce::Time::currentTimeMillis();
        if (now <= 0)
            return;
        id = watchWindows.open (static_cast<std::uint64_t> (now), codes, cause, blind);
        changed = id != 0;
    }
    else
        changed = watchWindows.update (id, codes, cause, blind);
    if (changed)
    {
        const juce::ScopedLock sl (handleLock);
        if (hyphaHandle != nullptr && priorWindow != watchWindows.selectedId())
            kirin_hypha_watch_retire_format_observations (hyphaHandle);
        publishWatchWindowUnderHandleLock();
    }
}

void KirinHyphaProcessorBase::touchWatchWindow (std::uint64_t id)
{
    const auto now = juce::Time::currentTimeMillis();
    const auto priorWindow = watchWindows.selectedId();
    if (now > 0 && watchWindows.touch (id, static_cast<std::uint64_t> (now)))
    {
        const juce::ScopedLock sl (handleLock);
        if (hyphaHandle != nullptr && priorWindow != watchWindows.selectedId())
            kirin_hypha_watch_retire_format_observations (hyphaHandle);
        publishWatchWindowUnderHandleLock();
    }
}

bool KirinHyphaProcessorBase::takeWatchViewRequest (std::uint64_t id, bool optIn, std::uint64_t& ticket,
                                                   hypha::watch::ViewCodes& codes, bool& invalid)
{
   #if JUCE_MAC && defined (KIRIN_HYPHA_WATCH_REQUEST_V1)
    const juce::ScopedTryLock lock (handleLock);
    if (!lock.isLocked() || hyphaHandle == nullptr || ! writesEnabled.load (std::memory_order_acquire))
        return false;
    const bool allowed = optIn && licenseIsOs();
   #if defined (KIRIN_HYPHA_WATCH_SHARED_PERMISSION_READER)
    if (allowed)
        kirin_hypha_watch_bind_shared_permission (hyphaHandle, +[]() noexcept -> std::uint8_t
        {
            try { return hypha::ui_preferences::sharedWatchViewEnabled() ? 1 : 0; }
            catch (...) { return 0; }
        });
   #endif
    kirin_hypha_watch_set_accepts (hyphaHandle, allowed ? 1 : 0);
    const auto window = watchWindows.own (id);
    if (!allowed || id == 0 || id != watchWindows.selectedId() || window.opened == 0
        || window.blind || watchWindows.latest().blind || window.codes == hypha::watch::ViewCodes {}) return false;
    KirinWatchRequest request {};
    if (!kirin_hypha_watch_take_request (hyphaHandle, id, &request)) return false;
    ticket = request.ticket;
    codes = { request.domain, request.page, request.target, request.time_range };
    invalid = ticket == 0 || request.reserved[0] || request.reserved[1]
        || request.reserved[2] || request.reserved[3];
    return true;
   #else
    juce::ignoreUnused (id, optIn, ticket, codes, invalid); // ABI absent: no product request route compiled.
    return false;
   #endif
}

void KirinHyphaProcessorBase::ackWatchViewRequest (std::uint64_t id, std::uint64_t ticket, std::uint8_t code)
{
   #if JUCE_MAC && defined (KIRIN_HYPHA_WATCH_REQUEST_V1)
    const juce::ScopedTryLock lock (handleLock);
    if (lock.isLocked() && hyphaHandle != nullptr && id == watchWindows.selectedId())
        kirin_hypha_watch_ack_request (hyphaHandle, id, ticket, code);
   #else
    juce::ignoreUnused (id, ticket, code);
   #endif
}

hypha::watch::CurrentAck KirinHyphaProcessorBase::confirmCurrentWatchViewRequest (std::uint64_t id, std::uint64_t ticket,
    std::uint64_t authority, std::uint64_t engine, hypha::watch::ViewCodes exact)
{
    using Outcome = hypha::watch::CurrentAck;
   #if JUCE_MAC && defined (KIRIN_HYPHA_WATCH_REQUEST_V1)
    const auto current = [&] {
        return id != 0 && ticket != 0 && engine != 0 && engine == watchViewEngineGeneration()
            && authority == restoreOrPairTicket() && (authority & 0xffffffffu) == 0
            && licenseIsOs() && ! measurementFormatHeld() && ! isHostRecording();
    };
    if (! current()) return Outcome::terminal;
    const juce::ScopedTryLock lock (handleLock);
    if (! lock.isLocked()) return current() ? Outcome::contended : Outcome::terminal;
    const auto window = watchWindows.own (id);
    if (! current() || hyphaHandle == nullptr || id != watchWindows.selectedId() || window.opened == 0
        || window.blind || watchWindows.latest().blind || window.codes != exact)
        return Outcome::terminal;
    const auto result = kirin_hypha_private_confirm_current_watch (hyphaHandle, id, ticket);
    if (result == static_cast<std::uint8_t> (Outcome::confirmed)) return Outcome::confirmed;
    if (result == static_cast<std::uint8_t> (Outcome::contended)) return Outcome::contended;
   #else
    juce::ignoreUnused (id, ticket, authority, engine, exact);
   #endif
    return Outcome::terminal;
}

bool KirinHyphaProcessorBase::confirmWatchViewRequest (std::uint64_t id, std::uint64_t ticket,
    std::uint64_t authority, std::uint64_t engine, hypha::watch::ViewCodes actual)
{
   #if JUCE_MAC && defined (KIRIN_HYPHA_WATCH_REQUEST_V1)
    const juce::ScopedTryLock lock (handleLock);
    if (!lock.isLocked() || hyphaHandle == nullptr || !licenseIsOs()
        || authority != restoreOrPairTicket() || (authority & 0xffffffffu) != 0
        || engine == 0 || engine != watchViewEngineGeneration())
        return false;
    const auto window = watchWindows.own (id);
    if (id == 0 || id != watchWindows.selectedId() || window.opened == 0
        || window.blind || watchWindows.latest().blind || window.codes == actual
        || !kirin_hypha_watch_applied_request (hyphaHandle, id, ticket, window.opened, window.touched,
                                              actual[0], actual[1], actual[2], actual[3]))
        return false;
    // Mirror the already committed readback locally. Never let the next ordinary timer
    // republish this same change as host, overwrite the request's cause, or send a second ACK.
    watchWindows.update (id, actual, hypha::watch::Cause::host, false);
    return true;
   #else
    juce::ignoreUnused (id, ticket, authority, engine, actual);
    return false;
   #endif
}
