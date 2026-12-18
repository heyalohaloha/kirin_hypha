#pragma once
// Real C++/Rust round trip; test fixture roots only.
#include "TestProcessorStorage.h"
#include "FixtureTickNotification.h"
#include "../src/PluginEditor.h"
#if KIRIN_HYPHA_PRE_DISPLAY
#include "ValidationStorageSandbox.h"
#else
#include "ReferenceValidationStorageSandbox.h"
#endif
#include "kirin_hypha_watch_metadata.h"
#include "WatchTransientVisibilityProbe.h"
#include "WatchTransientRecordFixture.h"
#include "WatchTransientRequestFixture.h"
#include "WatchLinkedStageDiagnostics.h"
#include <cstdlib>
#include <iostream>
#if JUCE_MAC && defined(KIRIN_HYPHA_WATCH_REQUEST_V1)
#include <sys/stat.h>
#include <utility>
#include <cstring>
namespace hypha::tests::watch_linked_product
{
using Linked314 = KirinHyphaEditor;
using Processor = KirinHyphaProcessorBase;
template <class Tag, typename Tag::Type Member> struct LinkedAccess
{
    friend typename Tag::Type privateMember (Tag) { return Member; }
};
inline void require (bool pass, const char* label)
{
    if (!pass) { std::cerr << "Linked Watch synthetic: " << label << '\n'; std::exit (1); }
}
struct HostChanges314 final : juce::AudioProcessorListener
{
    unsigned changes = 0;
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { ++changes; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override { ++changes; }
};
struct ProcessorServiceTickAccess { using Type = void (Processor::*) ();
    friend Type privateMember (ProcessorServiceTickAccess); };
template struct LinkedAccess<ProcessorServiceTickAccess, &Processor::timerCallback>;
struct ReadWatchTransient { using Type = hypha::watch::ViewCodes (Linked314::*) (bool&);
    friend Type privateMember (ReadWatchTransient); };
template struct LinkedAccess<ReadWatchTransient, &Linked314::readWatchView>;
struct EnableProcessorWritesAccess { using Type = void (Processor::*) ();
    friend Type privateMember (EnableProcessorWritesAccess); };
template struct LinkedAccess<EnableProcessorWritesAccess, &Processor::enableWritesNow>;
struct PublishLinked314 { using Type = void (Linked314::*) (bool, hypha::watch::Cause);
    friend Type privateMember (PublishLinked314); };
template struct LinkedAccess<PublishLinked314, &Linked314::publishWatchWindow>;
struct DispatchLinked314 { using Type = void (Linked314::*) ();
    friend Type privateMember (DispatchLinked314); };
template struct LinkedAccess<DispatchLinked314, &Linked314::serviceWatchRequest>;
struct WatchWindowIdAccess { using Type = std::uint64_t Linked314::*;
    friend Type privateMember (WatchWindowIdAccess); };
template struct LinkedAccess<WatchWindowIdAccess, &Linked314::watchWindowId>;
#if !KIRIN_HYPHA_PRE_DISPLAY
struct LocalBlindStateAccess { using Type = bool Linked314::*;
    friend Type privateMember (LocalBlindStateAccess); };
template struct LinkedAccess<LocalBlindStateAccess, &Linked314::localBlindOpen>;
#endif
struct GuardLinked314 { using Type = void (Linked314::*) ();
    friend Type privateMember (GuardLinked314); };
template struct LinkedAccess<GuardLinked314, &Linked314::guardWatchTransient>;
struct WatchRequestGuardsAccess { using Type = hypha::watch::RequestGuards (Linked314::*) (std::uint32_t);
    friend Type privateMember (WatchRequestGuardsAccess); };
template struct LinkedAccess<WatchRequestGuardsAccess, &Linked314::watchRequestGuards>;
struct RestoreCauseLinked314 { using Type = bool Linked314::*;
    friend Type privateMember (RestoreCauseLinked314); };
template struct LinkedAccess<RestoreCauseLinked314, &Linked314::watchRestoredView>;
struct MenuLinked314 { using Type = bool (Linked314::*) (int);
    friend Type privateMember (MenuLinked314); };
template struct LinkedAccess<MenuLinked314, &Linked314::handleWatchRequestMenu>;
struct RangeViewAccess { using Type = hypha::observatory::View Linked314::*;
    friend Type privateMember (RangeViewAccess); };
template struct LinkedAccess<RangeViewAccess, &Linked314::observatoryView>;
struct RefreshRangeAccess { using Type = void (Linked314::*) ();
    friend Type privateMember (RefreshRangeAccess); };
template struct LinkedAccess<RefreshRangeAccess, &Linked314::refreshObservatory>;
struct ClearRangeAccess { using Type = void (Linked314::*) (bool);
    friend Type privateMember (ClearRangeAccess); };
template struct LinkedAccess<ClearRangeAccess, &Linked314::clearWatchTransient>;
struct TimerRangeAccess { using Type = void (Linked314::*) ();
    friend Type privateMember (TimerRangeAccess); };
template struct LinkedAccess<TimerRangeAccess, &Linked314::timerCallback>;

inline void verifyWatchTransientLinked (const juce::File& sandbox, LinkedCase which)
{
    using hypha::watch::ViewCodes;
    const auto root = sandbox.getChildFile ("tmp/kirin");
    const auto preferences = hypha::ui_preferences::defaultFile();
    const auto marker = sandbox.getChildFile ("home/Library/Application Support/Kirin OS/identity.json");
    const auto* opt = "kirin-os-watch-view";
    require (root.isAChildOf (sandbox) && preferences.isAChildOf (sandbox)
        && marker.isAChildOf (sandbox) && !marker.exists() && !preferences.exists(),
        "strictly fresh, separate product fixture only");
    require (marker.getParentDirectory().createDirectory().wasOk()
       && storage::writeText (marker, R"({"license":"os"})"), "existing isolated synthetic license marker");
   #if KIRIN_HYPHA_PRE_DISPLAY
    constexpr auto snapshotName = "pre.json";
    constexpr auto role = Processor::Role::Pre;
    hypha::pre_display::Controller::placeUnderForTest (sandbox);
   #else
    constexpr auto snapshotName = "post.json";
    constexpr auto role = Processor::Role::Post;
   #endif
    StageDiagnostics stage (snapshotName, caseLabel (which));
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
    auto processorOwner = std::make_unique<Processor> (role); auto& processor = *processorOwner; // heap: Windows test threads have 1 MB stacks
    require (processor.wrapperType == juce::AudioProcessor::wrapperType_Undefined,
        "native test wrapper must not create an updater or network client");
    // Untitled/default state intentionally has no exact DAW session; it is not an eligible target.
    // Restore a fully synthetic saved session through the ordinary state XML reader.
    const auto session = juce::String ("00000000-0000-4000-8000-000000003150");
    juce::MemoryBlock stored;
    processor.getStateInformation (stored);
    auto xml = juce::AudioProcessor::getXmlFromBinary (stored.getData(), static_cast<int> (stored.getSize()));
    require (xml != nullptr, "synthetic state XML exists");
    xml->setAttribute ("project_uuid", "00000000-0000-4000-8000-000000003151");
    xml->setAttribute ("daw_session_uuid", session);
    juce::AudioProcessor::copyXmlToBinary (*xml, stored);
    processor.setStateInformation (stored.getData(), static_cast<int> (stored.getSize()));
    prepareFixtureProcessor (processor, 48000, 64);
    processor.refreshLicenseForUserAction();
    require (processor.licenseIsOs(), "fixture license positively observed, never read real account");
    (processor.*privateMember (EnableProcessorWritesAccess {})) ();
    require (fixtureStorageReady (processor), "normal isolated product writer started");
    processor.setObservatoryDomainPreference (0);
    processor.setObservatoryTargetPreference (0);
    processor.setObservatoryTimeRangePreference (0);
    auto editor = std::unique_ptr<Linked314> (dynamic_cast<Linked314*> (processor.createEditor()));
    require (editor != nullptr, "synthetic shipping editor");
    editor->setVisible (true);
    bool blind = false;
    const auto actual = [&] { return ((*editor).*privateMember (ReadWatchTransient {})) (blind); };
    const auto editorStep = [&] (Linked314& e, bool showing, bool dispatch)
    {
        (e.*privateMember (GuardLinked314 {})) ();
        auto& restore = e.*privateMember (RestoreCauseLinked314 {});
        const auto cause = std::exchange (restore, false) ? hypha::watch::Cause::restore : hypha::watch::Cause::host;
        (e.*privateMember (PublishLinked314 {})) (showing, cause);
        if (showing && dispatch) (e.*privateMember (DispatchLinked314 {})) ();
    };
    const auto tick = [&] (bool dispatch, bool recording = false)
    {
        // Real processor service retires the restore generation before the editor admits a request.
        // Only the optional synthetic host Record observation is injected.
        (processor.*privateMember (ProcessorServiceTickAccess {})) ();
        watch_record_fixture::withHostRecording (processor, recording,
            [&] { editorStep (*editor, editor->isVisible(), dispatch); });
        StageDiagnostics::PcmSample pcmTime (stage);
        juce::AudioBuffer<float> audio (2, 64), expected (2, 64);
        for (int channel = 0; channel != 2; ++channel)
            for (int frame = 0; frame != 64; ++frame)
                audio.setSample (channel, frame, static_cast<float> ((frame % 13) - 6)
                                 * (channel == 0 ? 0.03f : -0.02f));
        for (int channel = 0; channel != 2; ++channel)
            expected.copyFrom (channel, 0, audio, channel, 0, 64);
        juce::MidiBuffer midi;
        processor.processBlock (audio, midi);
        for (int channel = 0; channel != 2; ++channel)
            require (std::memcmp (audio.getReadPointer (channel), expected.getReadPointer (channel),
                                  64 * sizeof (float)) == 0, "positive synthetic PCM control");
    };
    FixtureTickNotification poll { 12 };
    const auto eventually = [&] (auto condition, const char* reason, bool dispatch = true, bool recording = false)
    {
        const auto until = juce::Time::getMillisecondCounterHiRes() + 12000.0;
        for (;;)
        {
            tick (dispatch, recording);
            if (condition()) { stage.mark (reason); return; }
            if (!poll.before (until))
            {
                stage.mark ("fixture wait reached its existing deadline");
                const auto why = hypha::watch::refuseViewRequest (((*editor).*privateMember (WatchRequestGuardsAccess {}))
                                  (juce::Time::getMillisecondCounter()));
                std::cerr << "Linked Watch synthetic timeout: role=" << snapshotName << " editor_guard="
                          << (why ? static_cast<int> (*why) : 0)
                          << " engine_ready=" << (processor.watchViewEngineGeneration() != 0) << '\n';
                require (false, reason);
                return;
            }
        }
    };
    const ViewCodes base { 1, 1, 1, 0 }, time { 2, 3, 1, 1 };
    require (actual() == base && !blind, "known actual LEVEL starts");
    juce::File file;
    juce::var wire;
    eventually ([&]
    {
        const auto matches = root.findChildFiles (juce::File::findFiles, true, snapshotName);
        if (matches.isEmpty()) return false;
        require (matches.size() == 1 && matches[0].isAChildOf (root)
            && !matches[0].isSymbolicLink(), "only own synthetic product receipt");
        file = matches[0];
        wire = juce::JSON::parse (file.loadFileAsString());
        return wire["instance_id"].toString() == processor.instanceId()
            && static_cast<juce::int64> (wire["host_process_id"]) == getpid()
            && wire["watch_owner_id"].toString().isNotEmpty()
            && wire["daw_session_id"].toString() == session;
    }, "the existing Rust watch writer produced an exact local owner");
    const auto update = [&] { wire = juce::JSON::parse (file.loadFileAsString()); stage.observe (wire); };
    require (juce::JSON::toString (wire["link"]["accepts"], true) == "[]"
        && hypha::ui_preferences::read (preferences, opt) != "on", "reverse is OFF by default");
    require (((*editor).*privateMember (MenuLinked314 {})) (19431), "exercise the ordinary opt-in action");
    eventually ([&] { update(); return juce::JSON::toString (wire["link"]["accepts"], true) == R"(["view/1"])"; },
        "positive real Rust opt-in publication");
    eventually ([&] {
        // Wait for the real production restore/format grace, not an invented fixture clock.
        return !hypha::watch::refuseViewRequest (((*editor).*privateMember (WatchRequestGuardsAccess {}))
                   (juce::Time::getMillisecondCounter())).has_value()
            && processor.watchViewEngineGeneration() != 0;
    }, "positive exact editor is outside the normal restore grace before sending an intent");
    const auto requestFile = file.getSiblingFile ("link_request." + processor.instanceId() + ".json");
    require (requestFile.isAChildOf (root) && !requestFile.exists(), "own fixture request file");
    const auto request = [&] (const juce::String& id, bool expired = false, const char* range = "30s",
                              bool currentLevel = false)
    {
        auto target = juce::DynamicObject::Ptr (new juce::DynamicObject());
        for (const auto* key : { "instance_id", "daw_session_id", "host_process_id", "watch_owner_id" })
            target->setProperty (key, wire[key]);
        auto requestJson = juce::JSON::parse (R"({"version":1,"kind":"view/1","issuer":{"product":"kirin-os","device":"synthetic","epoch":"test"},"ttl_ms":3000,"view":{"domain":"time","page":"history","target":"absolute","time_range":"30s"}})");
        auto* record = requestJson.getDynamicObject();
        auto* view = requestJson["view"].getDynamicObject();
        require (record != nullptr && view != nullptr, "test request definition");
        view->setProperty ("time_range", range);
        record->setProperty ("target", juce::var (target.get()));
        record->setProperty ("request_id", id);
        if (currentLevel) watch_record_fixture::setLevel (*record);
        record->setProperty ("issued_at_ms", juce::Time::currentTimeMillis() - (expired ? 4500 : 0));
        require (storage::writeText (requestFile, juce::JSON::toString (requestJson, true))
            && ::chmod (requestFile.getFullPathName().toRawUTF8(), S_IRUSR | S_IWUSR) == 0,
            "publish only this synthetic owned fixture");
    };
    const auto ackSeq = [&] (const juce::String& id) -> juce::var
    {
        const auto ack = wire["link"]["ack"];
        if (auto* rows = ack.getArray())
            for (const auto& row : *rows)
                if (row["request_id"].toString() == id && row["code"].toString() == "applied") return row["seq"];
        return {};
    };
    const auto checkRefusal = [&] (const juce::String& id, const char* expected, bool recording = false)
    {
        watch_request_fixture::requireRefusal (id, expected, recording, wire,
            [&] { request (id, false, "30s", recording); }, update, eventually, require);
    };
    if (which == LinkedCase::freshOptOut)
    {
        // Prime the unchanged polling cache just before the shared file records OFF.
        const auto idleUntil = juce::Time::getMillisecondCounterHiRes() + 1030.0;
        { FixtureTickNotification idleTick { 15 }; do { tick (false); } while (idleTick.before (idleUntil)); }
        tick (true); update();
        require (juce::JSON::toString (wire["link"]["accepts"], true) == R"(["view/1"])", "positive shared ON offer");
        const auto freshUntil = juce::Time::getMillisecondCounterHiRes() + 900.0;
        require (hypha::ui_preferences::write (preferences, opt, "off"), "independent fixture preference writer records OFF");
        const auto id = juce::String ("00000000-0000-4000-8000-000000000342");
        request (id);
        bool off = false;
        do
        {
            tick (true); update();
            require (actual() == base, "an immediately disabled editor must not paint the pending page");
            require (juce::JSON::toString (wire["link"]["ack"], true) == "[]", "no receipt for unread intent");
            off = juce::JSON::toString (wire["link"]["accepts"], true) == "[]";
        } while (!off && poll.before (freshUntil));
        stage.mark ("fresh OFF readback");
        require (off && ackSeq (id).isVoid(), "fresh OFF stops offering reverse without a new receipt");
        require (requestFile.deleteFile(), "discard only own synthetic fixture request");
        editor.reset(); processor.releaseResources(); return;
    }
    if (which == LinkedCase::baseline) watch_record_fixture::verify (base, wire, actual, checkRefusal, require);
    const auto first = juce::String ("00000000-0000-4000-8000-000000000314");
    const auto second = juce::String ("00000000-0000-4000-8000-000000000315");
    juce::MemoryBlock before, after, prefBefore, prefAfter;
    processor.getStateInformation (before);
    require (preferences.loadFileAsData (prefBefore), "read only opted-in fixture preference bytes");
    const auto pair = processor.pairStatus();
    const auto keep = processor.keepPhase();
    const auto record = processor.isRecording();
    HostChanges314 listener;
    processor.addListener (&listener);
    request (first);
    eventually ([&] { update(); return !ackSeq (first).isVoid(); }, "real changed-readback ACK");
    require (actual() == time && !blind && wire["view"]["cause"].toString() == "request:" + first
        && ackSeq (first) == wire["view"]["seq"], "real Rust cause/ACK belongs to actually rendered view");
    const auto seq = wire["view"]["seq"];
    stage.startContinuity (wire);
    request (second);
    eventually ([&] { update(); return !ackSeq (second).isVoid(); }, "same-view real ACK");
    const bool actualUnchanged = actual() == time;
    stage.endContinuity (wire, ackSeq (second), actualUnchanged);
    require (actualUnchanged && wire["view"]["seq"] == seq && ackSeq (second) == seq
        && wire["view"]["cause"].toString() == "request:" + first, "same view keeps its old sequence/cause");
    processor.getStateInformation (after);
    require (before == after && listener.changes == 0 && processor.pairStatus() == pair
        && processor.keepPhase() == keep && processor.isRecording() == record
        && preferences.loadFileAsData (prefAfter) && prefBefore == prefAfter,
        "no change to native XML, host notifications, pair, Keep, Record or sandbox preference bytes");
    const auto elected = [&] { return (*editor).*privateMember (WatchWindowIdAccess {}); };
    const auto nextTicket = [&] (const juce::String& id, bool otherRange = false)
    {
        const auto expected = otherRange ? ViewCodes { 2, 3, 1, 2 } : time;
        return watch_request_fixture::takeAfterSelection (processor, id, expected, elected,
            [&] { request (id, false, otherRange ? "2m" : "30s"); }, eventually, require);
    };
    const auto retireFile = [&] { require (requestFile.deleteFile(), "retire only this fixture request"); };
    if (which != LinkedCase::baseline)
    {
        if (which == LinkedCase::untouchedClose || which == LinkedCase::destroyed || which == LinkedCase::rapidHide)
        {
            const auto pending = juce::String ("00000000-0000-4000-8000-000000000601");
            const auto pendingTicket = nextTicket (pending, true);
            const auto path = which == LinkedCase::untouchedClose ? VisibilityPath::pollHidden
                : which == LinkedCase::destroyed ? VisibilityPath::destroy : VisibilityPath::sameTurn;
            verifyBorrowedWindowRetirement (path, editor, processor, base, time, ViewCodes { 2, 3, 1, 2 }, pendingTicket, actual, elected,
                [&] { ((*editor).*privateMember (TimerRangeAccess {})) (); }, [&] { tick (false); }, require);
            update();
            juce::MemoryBlock current, currentPref;
            processor.getStateInformation (current);
            require (ackSeq (pending).isVoid() && before == current && listener.changes == 0
                && preferences.loadFileAsData (currentPref) && prefBefore == currentPref,
                "a retired request did not apply or write state/settings or notify the host");
        }
        else
        {
            // The normal changed and same-view Rust ACKs were positively proved above.
            // Do not replace or re-elect that owner merely to add a display-only control.
            auto control = std::unique_ptr<Linked314> (dynamic_cast<Linked314*> (processor.createEditor()));
            require (control != nullptr, "sibling editor on the same synthetic processor");
            auto& controlView = (*control).*privateMember (RangeViewAccess {});
            require (((*control).*privateMember (ReadWatchTransient {})) (blind) == base,
                "sibling editor still reads saved LEVEL");
            const auto controlRange = controlView.selectedTimeRange();
            using Range = hypha::observatory::TimeRange;
            const bool changed = which == LinkedCase::changedWidth;
            const char* width = changed ? "2m" : "30s";
            const ViewCodes expected { 2, 3, 1, static_cast<std::uint8_t> (changed ? 2 : 1) };
            auto& liveView = (*editor).*privateMember (RangeViewAccess {});
            require (static_cast<bool> (liveView.onTimeRangeChange), "ordinary menu callback is bound");
            liveView.onTimeRangeChange (changed ? Range::minutes2 : Range::seconds30);
            require (actual() == expected, "explicit width must take ownership without restoring LEVEL");
            ((*editor).*privateMember (ClearRangeAccess {})) (false);
            ((*editor).*privateMember (RefreshRangeAccess {})) ();
            ((*control).*privateMember (RefreshRangeAccess {})) ();
            eventually ([&] { update(); return actual() == expected && wire["view"]["cause"].toString() == "user"
                && wire["view"]["time_range"].toString() == width; },
                "width remains on TIME after clear/refresh and real Watch readback has user origin");
            processor.getStateInformation (after);
            juce::MemoryBlock prefAfterWidth; // loadFileAsData appends; read into a fresh block.
            require (before == after && listener.changes == 0 && processor.pairStatus() == pair
                && processor.keepPhase() == keep && processor.isRecording() == record
                && preferences.loadFileAsData (prefAfterWidth) && prefBefore == prefAfterWidth
                && ((*control).*privateMember (ReadWatchTransient {})) (blind) == base
                && controlView.selectedTimeRange() == controlRange,
                "explicit width is local to its editor, with no shared range change, settings or host effect");
            if (changed) verifyManualWindowScreen (editor, expected, actual, elected,
                [&] { ((*editor).*privateMember (TimerRangeAccess {})) (); },
                [&] { ((*editor).*privateMember (RefreshRangeAccess {})) (); },
                [&] { editorStep (*editor, true, false); }, require);
            control.reset();
        }
        require (requestFile.deleteFile(), "remove only consumed width fixture request");
        require (((*editor).*privateMember (MenuLinked314 {})) (19431), "disable in this fixture before independent re-run");
        std::cout << "Linked Watch window: " << (which == LinkedCase::changedWidth ? "changed-2m"
            : which == LinkedCase::sameWidth ? "explicit-30s" : which == LinkedCase::destroyed ? "destroyed"
            : which == LinkedCase::rapidHide ? "rapid-hide" : "untouched-close") << " PASS\n";
        processor.removeListener (&listener);
        editor.reset();
        processor.releaseResources();
        return;
    }
    require (requestFile.deleteFile(), "remove only the synthetic request already consumed");
    require (((*editor).*privateMember (MenuLinked314 {})) (19431), "opt back out explicitly");
    eventually ([&] { update(); return actual() == base && wire["view"]["cause"].toString() == "restore"
        && juce::JSON::toString (wire["link"]["accepts"], true) == "[]"; },
        "opt-out restores actual prior page and removes capability");
    // Distinct guard outcomes are not substitutes for the positive actual-readback controls above.
    require (((*editor).*privateMember (MenuLinked314 {})) (19431), "re-enable only in isolated fixture");
    eventually ([&] { update(); return juce::JSON::toString (wire["link"]["accepts"], true) == R"(["view/1"])"; },
        "accepted scoped writer is live before lifecycle checks");
    const auto expiry = juce::String ("00000000-0000-4000-8000-000000000316");
    request (expiry, true);
    eventually ([&] { update(); const auto acks = wire["link"]["ack"]; if (auto* rows = acks.getArray())
        for (const auto& row : *rows) if (row["request_id"].toString() == expiry && row["code"].toString() == "expired") return true;
        return false; }, "expired request reached the live writer and returned expired");
    require (actual() == base && ackSeq (expiry).isVoid(), "expired request did not paint or apply");
    const auto oldWindow = elected();
    const auto handoff = juce::String ("00000000-0000-4000-8000-000000000317");
    const auto handoffTicket = nextTicket (handoff);
    const auto initialGeneration = processor.watchViewEngineGeneration();
    auto other = std::unique_ptr<Linked314> (dynamic_cast<Linked314*> (processor.createEditor()));
    require (other != nullptr, "second actual editor for the same producer");
    other->setVisible (true);
    editorStep (*other, true, false);
    const auto otherWindow = (*other).*privateMember (WatchWindowIdAccess {});
    require (oldWindow != 0 && otherWindow != 0 && otherWindow != oldWindow, "two real exact window IDs");
    require (!processor.confirmWatchViewRequest (oldWindow, handoffTicket, processor.restoreOrPairTicket(),
                                                 initialGeneration, time), "previous winner cannot commit after handoff");
    require (!processor.confirmWatchViewRequest (otherWindow, handoffTicket, processor.restoreOrPairTicket(),
                                                 initialGeneration, time), "new winner cannot inherit already-taken ticket");
    require (actual() == base && ((*other).*privateMember (ReadWatchTransient {})) (blind) == base,
             "neither real editor has been moved by an old window ticket");
    retireFile();
    stage.mark ("two-window handoff validated");
    other.reset();
    tick (false);
    update();
    require (ackSeq (handoff).isVoid(), "handoff emitted no incorrect applied receipt");

    const auto closed = juce::String ("00000000-0000-4000-8000-000000000318");
    const auto closedTicket = nextTicket (closed);
    editor->setVisible (false);
    tick (false);
    require (elected() == 0 && !processor.confirmWatchViewRequest (oldWindow, closedTicket,
        processor.restoreOrPairTicket(), initialGeneration, time), "hidden editor is retired before commit");
    retireFile();
    checkRefusal ("00000000-0000-4000-8000-000000000321", "closed");
    require (actual() == base, "fresh closed request must not change either page or ownership");
    retireFile();
    editor->setVisible (true);
    tick (false);
    require (elected() != 0 && elected() != oldWindow && actual() == base,
        "reopen uses a new lifetime and the actual saved view");
    require (!processor.confirmWatchViewRequest (elected(), closedTicket, processor.restoreOrPairTicket(),
        initialGeneration, time), "reopened editor cannot use a closed lifetime's receipt");
    update();
    require (ackSeq (closed).isVoid(), "close emitted no incorrect applied receipt");
   #if !KIRIN_HYPHA_PRE_DISPLAY
    const auto blindId = juce::String ("00000000-0000-4000-8000-000000000319");
    const auto blindTicket = nextTicket (blindId);
    auto& blindOpen = (*editor).*privateMember (LocalBlindStateAccess {});
    blindOpen = true; // synthetic UI state only, no audition, pairing, Record or output owner changes
    eventually ([&] { update(); return wire["link"]["hold"].toString() == "blind"; },
        "real publication marks BLIND independently of closed and leaves no view", false);
    require (wire["view"].isVoid() && !processor.confirmWatchViewRequest (elected(), blindTicket,
        processor.restoreOrPairTicket(), initialGeneration, time) && ackSeq (blindId).isVoid(),
        "BLIND drops the taken ticket and leaks no view or successful ACK");
    retireFile();
    checkRefusal ("00000000-0000-4000-8000-000000000322", "busy_blind");
    require (wire["view"].isVoid() && wire["link"]["hold"].toString() == "blind",
             "the refusal must not emit a hidden view or end the hold");
    retireFile();
    blindOpen = false;
    tick (false);
    require (actual() == base && !blind, "leaving synthetic BLIND retains the prior page");
   #endif

    const auto restarting = juce::String ("00000000-0000-4000-8000-000000000320");
    const auto restartTicket = nextTicket (restarting);
    editor.reset();
    retireFile();
    prepareFixtureProcessor (processor, 44100, 64);
    processor.refreshLicenseForUserAction();
    (processor.*privateMember (EnableProcessorWritesAccess {})) ();
    require (fixtureStorageReady (processor) && processor.watchViewEngineGeneration() != initialGeneration,
        "incompatible format really replaced the synthetic processor engine");
    editor = std::unique_ptr<Linked314> (dynamic_cast<Linked314*> (processor.createEditor()));
    require (editor != nullptr, "synthetic replacement editor");
    editor->setVisible (true);
    tick (false);
    require (!processor.confirmWatchViewRequest (elected(), restartTicket, processor.restoreOrPairTicket(),
        initialGeneration, time) && actual() == base, "previous engine generation has no display authority");
    static_cast<void> (((*editor).*privateMember (MenuLinked314 {})) (19431));
    stage.mark ("new engine receipt rejected");
    std::cout << "Linked Watch: changed, same, restore, expired, handoff, closed, new engine and PCM PASS\n";
    processor.removeListener (&listener);
    editor.reset();
    processor.releaseResources();
}
}
#endif
namespace hypha::tests::watch_linked_product
{
inline void verifyIfMac ([[maybe_unused]] LinkedGroup group = LinkedGroup::all)
{
   #if JUCE_MAC
    #if defined(KIRIN_HYPHA_WATCH_REQUEST_V1)
    for (const auto which : { LinkedCase::baseline, LinkedCase::changedWidth, LinkedCase::sameWidth,
                             LinkedCase::untouchedClose, LinkedCase::destroyed, LinkedCase::rapidHide, LinkedCase::freshOptOut })
    {
        if (!linkedCaseInGroup (which, group)) continue;
     #if KIRIN_HYPHA_PRE_DISPLAY
        ValidationStorageSandbox separate; // PRE intentionally has no POST Reference service.
     #else
        ReferenceValidationStorageSandbox separate;
     #endif
        verifyWatchTransientLinked (separate.directory(), which);
    }
    #else
    std::cerr << "macOS linked Watch product test requires the real v1 ABI, never a skip\n";
    std::exit (1);
    #endif
   #endif
}
}
