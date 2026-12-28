#include "PluginEditor.h"
#include "HyphaWatchPermissionDescription.h"
#include "kirin_hypha_watch_metadata.h"

namespace
{
constexpr int menuAction = 19431;

struct MachineOptIn
{
    bool enabled = false, readOnce = false, forceOff = false;
    double readAt = 0.0;
    bool keepsLocalPermission() const noexcept { return ! forceOff; }
    bool readFresh() const
    {
        return ! forceOff && hypha::ui_preferences::sharedWatchViewEnabled();
    }
    bool read()
    {
        if (forceOff) return false; // never reload a still-enabled file after a failed OFF write in this process.
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (! readOnce || ! hypha::watch::TransientView::recentUptime (now, readAt))
        {
            enabled = readFresh();
            readOnce = true;
            readAt = now;
        }
        return enabled;
    }
    bool writeExplicitly (bool next)
    {
        const auto saved = hypha::ui_preferences::write (hypha::ui_preferences::defaultFile(), hypha::ui_preferences::watchViewKey,
                                                         next ? "on" : "off");
        if (saved) { enabled = next; forceOff = false; }
        else { enabled = false; forceOff = true; } // never re-enable without a successful explicit write.
        readOnce = true;
        readAt = juce::Time::getMillisecondCounterHiRes();
        return saved;
    }
};
MachineOptIn& optIn() { static MachineOptIn shared; return shared; }

bool requestAbiAvailable() noexcept
{
   #if JUCE_MAC && defined (KIRIN_HYPHA_WATCH_REQUEST_V1)
    return true;
   #else
    return false; // Separate worktree with no Rust ABI; do not advertise or enable a product route.
   #endif
}
}

hypha::watch::RequestGuards KirinHyphaEditor::watchRequestGuards (std::uint32_t now)
{
    using namespace hypha::output_owner;
    const auto states = processorRef.outputStates();
    bool blind = has (states, State::liveBlind) || has (states, State::localBlind) || has (states, State::versionBlind);
    bool pendingListen = false;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    blind = blind || blindRunning() || (liveCompareStartAfterReturnUntil > 0.0 && liveCompareStartAfterReturnBlind);
    pendingListen = liveCompareStartAfterReturnUntil > 0.0 && !liveCompareStartAfterReturnBlind;
   #endif
    const bool listen = pendingListen || has (states, State::liveFinishing) || has (states, State::liveHeld)
        || has (states, State::audition) || has (states, State::auditionHeld) || has (states, State::candidateSession)
        || has (states, State::referenceReturning) || has (states, State::referenceLowered)
        || (!blind && (has (states, State::liveSession) || has (states, State::liveSessionLowered)));
    const auto uptime = juce::Time::getMillisecondCounterHiRes();
    const auto recent = [now, uptime] (auto event, const auto& observedUptime)
    {
        // The short counter is useful to existing in-process callers; positive live
        // events carry monotonic uptime so a full 32-bit rollover cannot re-arm them.
        return observedUptime ? hypha::watch::TransientView::recentUptime (uptime, *observedUptime)
                              : hypha::watch::TransientView::recent (now, event);
    };
    const auto authority = processorRef.restoreOrPairTicket();
    const bool restoring = authority != watchTransient.authority || (authority & 0xffffffffu) != 0
        || has (states, State::liveRestoring)
        || (watchTransient.restoreSeen && recent (watchTransient.restoreAt, watchTransient.restoreUptime));
    return { has (states, State::record) || processorRef.isHostRecording(), listen, blind,
        processorRef.isNonRealtime(), restoring,
        watchTransient.localSeen && recent (watchTransient.lastLocal, watchTransient.localUptime),
        isVisible() && (getPeer() == nullptr || isShowing()) };
}

void KirinHyphaEditor::noteWatchLocalAction() noexcept
{
    ++watchTransient.localSerial;
    watchTransient.localSeen = true;
    watchTransient.lastLocal = juce::Time::getMillisecondCounter();
    watchTransient.localUptime = juce::Time::getMillisecondCounterHiRes();
}

void KirinHyphaEditor::paintWatchTransient (hypha::watch::ViewCodes view, std::uint8_t storedRange)
{
    // The two admitted bodies have no audition or optional analyser. Never call the
    // ordinary editor navigation/Preference setters or notify the host in this path.
    using namespace hypha::observatory;
    observatoryDomain = view[0] == 2 ? Domain::time : Domain::level;
    observatoryView.setDomain (observatoryDomain);
    observatoryView.setTimeRange (timeRangeFromState (storedRange));
    nextTimeSnapshotMs = 0.0;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    updateTimePageNavigation();
   #endif
    layoutBodyAndFeedback();
    repaint();
}

void KirinHyphaEditor::clearWatchTransient (bool localUser)
{
    if (localUser) noteWatchLocalAction();
    if (!watchTransient.base) return;
    const auto base = *watchTransient.base;
    watchTransient.base.reset();
    paintWatchTransient (base, watchTransient.baseRange);
    if (!localUser) watchRestoredView = true;
}

void KirinHyphaEditor::retireHiddenWatchView (bool explicitVisibility)
{
    // Every build must withdraw a hidden window at its visibility event.
    // Non-request builds only close the publication; there is no borrowed view to undo.
    if (explicitVisibility && ! requestAbiAvailable())
    {
        publishWatchWindow (false);
        return;
    }
    (void) watchTransient.currentAckRetry.consume();
    clearWatchTransient (false);
    publishWatchWindow (false);
}

void KirinHyphaEditor::chooseWatchTimeRange (hypha::observatory::TimeRange range)
{
    if (observatoryDomain == hypha::observatory::Domain::time && (watchTransient.base || watchTransient.ownsLocalTime))
    {
        // The explicit local click ends the borrowed view without writing the saved domain or range.
        noteWatchLocalAction();
        watchTransient.base.reset();
        watchTransient.ownsLocalTime = true;
        observatoryView.setTimeRange (range);
        publishUserWatchView();
        return;
    }
    if (watchTransient.base)
    {
        clearWatchTransient (true);
        observatoryView.setTimeRange (range);
        publishUserWatchView();
    }
    processorRef.setObservatoryTimeRangePreference (watchUserTimeRange = hypha::observatory::stateValue (range));
}

void KirinHyphaEditor::guardWatchTransient()
{
    if (!requestAbiAvailable()) return;
    const auto now = juce::Time::getMillisecondCounter();
    const auto authority = processorRef.restoreOrPairTicket();
    const bool changedRestore = (authority >> 32) != (watchTransient.authority >> 32);
    if (changedRestore)
    {
        watchTransient.restoreAt = now; watchTransient.restoreSeen = true;
        watchTransient.restoreUptime = juce::Time::getMillisecondCounterHiRes();
    }
    watchTransient.authority = authority;
    const auto engine = processorRef.watchViewEngineGeneration();
    const auto changedEngine = watchTransient.engineGeneration != engine;
    watchTransient.engineGeneration = engine;
    if (changedEngine || changedRestore || (authority & 0xffffffffu) != 0)
        watchTransient.ownsLocalTime = false;
    if (!watchTransient.base) return;
    const auto g = watchRequestGuards (now);
    if (!processorRef.licenseIsOs() || !optIn().read() || g.recordBusy || g.listen || g.blind
        || g.offline || g.restore || !g.showing || changedEngine || engine == 0 || processorRef.measurementFormatHeld())
        clearWatchTransient (false);
}

void KirinHyphaEditor::serviceWatchRequest()
{
    if (!requestAbiAvailable() || watchWindowId == 0)
    {
        (void) watchTransient.currentAckRetry.consume();
        return;
    }
    using namespace hypha::watch;
    auto now = juce::Time::getMillisecondCounter();
    const auto window = watchWindowId, authority = processorRef.restoreOrPairTicket();
    const auto engine = processorRef.watchViewEngineGeneration();
    const auto local = watchTransient.localSerial;
    if (const auto retry = watchTransient.currentAckRetry.consume())
    {
        bool blind = false;
        const auto view = readWatchView (blind);
        const CurrentViewAck actual { window, retry->ticket, authority, engine, local, view };
        auto stamp = retry->permission;
        if (! blind && stamp && retry->stillCurrent (actual) && optIn().keepsLocalPermission()
            && ! refuseViewRequest (watchRequestGuards (juce::Time::getMillisecondCounter())))
        {
            if (const auto lease = hypha::ui_preferences::holdWatchPermission (stamp))
                (void) processorRef.confirmCurrentWatchViewRequest (window, retry->ticket, authority, engine, view);
        }
        return; // Never retry twice or take another request on this timer.
    }
    bool invalid = false;
    std::uint64_t ticket = 0;
    ViewCodes request {};
    if (!processorRef.takeWatchViewRequest (window, processorRef.licenseIsOs() && optIn().read(),
                                            ticket, request, invalid)) return;
    const auto ack = [&](RequestAck code) { processorRef.ackWatchViewRequest (window, ticket, static_cast<std::uint8_t> (code)); };
    if (auto why = refuseViewRequest (watchRequestGuards (now))) { ack (*why); return; }
    if (invalid) { ack (RequestAck::invalid); return; }
   #if !KIRIN_HYPHA_PRE_DISPLAY
    if (isPost && analysisPage != AnalysisPage::meters) { ack (RequestAck::unsupported); return; }
   #endif
    bool blind = false;
    const auto prior = readWatchView (blind);
    const auto expected = resolveTransientView (prior, request);
    if (!expected) { ack (RequestAck::unsupported); return; }
    const auto beforeRange = hypha::observatory::stateValue (observatoryView.selectedTimeRange());
    if (window != watchWindowId || authority != processorRef.restoreOrPairTicket()
        || engine == 0 || engine != processorRef.watchViewEngineGeneration() || processorRef.measurementFormatHeld()) return;
    // Another process can turn this off while the ordinary polling cache still says ON.
    if (!optIn().readFresh()) { ack (RequestAck::off); return; }
    if (prior == *expected)
    {
        // Confirming without a redraw is still a request; Record
        // can become active while the current view/setting is read.
        if (auto why = refuseViewRequest (watchRequestGuards (juce::Time::getMillisecondCounter())))
            ack (*why);
        else
        {
            CurrentViewAck pending { window, ticket, authority, engine, local, prior };
            if (optIn().keepsLocalPermission())
                if (const auto lease = hypha::ui_preferences::holdWatchPermission (pending.permission))
                    watchTransient.currentAckRetry.remember (pending,
                        processorRef.confirmCurrentWatchViewRequest (window, ticket, authority, engine, prior));
        }
        return;
    }
    // Keep the existing shared reader lease on the message thread until the
    // applied readback has completed. The earlier freshness check is not a lease.
    std::shared_ptr<const hypha::ui_preferences::WatchPermissionStamp> permission;
    const auto lease = hypha::ui_preferences::holdWatchPermission (permission);
    if (! lease || ! optIn().readFresh()) { ack (RequestAck::off); return; }
    const auto range = static_cast<std::uint8_t> ((*expected)[3] != 0 ? (*expected)[3] - 1 : beforeRange);
    paintWatchTransient (*expected, range);
    const auto actual = readWatchView (blind);
    if (window != watchWindowId) return; // never roll back into a newer window/lifetime.
    if (local != watchTransient.localSerial) { ack (RequestAck::user); return; }
    now = juce::Time::getMillisecondCounter();
    const auto rollback = [&] { paintWatchTransient (prior, beforeRange); };
    if (auto why = refuseViewRequest (watchRequestGuards (now)))
    {
        rollback(); ack (*why); return;
    }
    if (!sameRenderedView (*expected, [&] { return actual; }) || blind)
    {
        rollback(); ack (RequestAck::unsupported); return;
    }
    // Do not publish an applied ACK if permission is lost after painting.
    if (! optIn().readFresh()) { rollback(); return; }
    if (!processorRef.confirmWatchViewRequest (window, ticket, authority, engine, actual))
    {
        rollback(); return;
    }
    if (!watchTransient.base) { watchTransient.base = prior; watchTransient.baseRange = beforeRange; }
}

void KirinHyphaEditor::addWatchRequestMenu (juce::PopupMenu& menu)
{
    if (!requestAbiAvailable() || !processorRef.licenseIsOs()) return;
    const auto label = hypha::i18n::tr ("Allow Kirin OS to open pages here");
    juce::PopupMenu detail;
    const auto context = observatoryView.presentationContext();
    const auto describe = [&] (int row, const juce::String& text)
    {
        detail.addCustomItem (row, std::make_unique<hypha::watch::PermissionDescription> (text, context), nullptr, text);
    };
    describe (menuAction + 1, hypha::i18n::tr ("Pages change here only when you press Open in Hypha in Kirin OS."));
    describe (menuAction + 2, hypha::i18n::tr ("Project settings stay as they are."));
    detail.addItem (menuAction, label, true, optIn().read());
    menu.addSubMenu (label, detail);
}

bool KirinHyphaEditor::handleWatchRequestMenu (int id)
{
    if (id != menuAction) return false;
    if (!requestAbiAvailable() || !processorRef.licenseIsOs() || informationBlockedByBlind()) return true;
    const bool next = !optIn().read();
    if (!optIn().writeExplicitly (next))
        showActionNotice (next ? "Permission was not saved. It is still off."
                               : "Permission is off here, but the change could not be saved.");
    else feedbackStrip.faults.resolved ({ hypha::fault::Id::settings, hypha::fault::Operation::permission });
    if (!next)
    {
        (void) watchTransient.currentAckRetry.consume();
        clearWatchTransient (false);
    }
    // Synchronize the existing engine's opt-in without consuming a request from this click.
    bool unusedInvalid = false; std::uint64_t unusedTicket = 0; hypha::watch::ViewCodes unusedView {};
    processorRef.takeWatchViewRequest (0, optIn().read(), unusedTicket, unusedView, unusedInvalid);
    return true;
}
