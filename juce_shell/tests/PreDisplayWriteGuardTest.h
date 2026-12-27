#pragma once
#include "PreDisplayLeaseScheduleTest.h"
#include "StorageWriteGuardStartup.h"
#include "ShippingDisabledGuardTest.h"
#include "../src/AtomicFile.h"
#include "TestTemporaryDirectory.h"
#include "TestPathBudget.h"
#include "../src/pre_display/PreDisplayPresence.h"
#include <optional>
#include <iostream>
namespace hypha::tests {
template<class Require> void verifyPreDisplayWrites(const juce::File& root, Require require, bool guarded) {
    namespace pd=pre_display;
    namespace guard=storage::write_guard;
    int assertions=0;
    const auto check=[&](bool ok,const char* message){++assertions;require(ok,message);};
    pd::RuntimeIdentity identity;
    identity.instanceId="guard-instance"; identity.projectUuid="guard-project";
    identity.hostProcessId=1;
    if(guarded) verifyPreDisplayLeaseSchedule(root,require);
    pd::ClockSnapshot clock; clock.sampleRate=48000.0;
    const auto destination=root.getChildFile("publish");
    if(guarded) {
        guard::ScopedFixturePolicy deny({{}, {}});
        const auto entries=guard::permittedMutationEntries();
        check(!pd::writePresence(destination,identity,clock,1000,1000),"denied presence publication");
        check(!pd::writeCapability(destination,identity,1000),"denied capability publication");
        check(!destination.exists() && entries==guard::permittedMutationEntries(),
              "rejected publications do not mkdir or enter mutation");
    }
    check(pd::writePresence(destination,identity,clock,1000,1000),"isolated presence publication");
    check(pd::writeCapability(destination,identity,1000),"isolated capability publication");
    const auto presence=destination.getChildFile("presence/guard-instance.json");
    const auto capability=destination.getChildFile("capability/guard-instance.json");
    const auto before=presence.loadFileAsString();
    check(before.endsWithChar('\n') && !before.contains("\r"),"publication retains LF bytes");
    check(static_cast<juce::int64>(juce::JSON::parse(before).getProperty("lease_expires_at_ms",{}))==2500,
          "presence lease remains 1500ms");
    check(pd::writePresence(destination,identity,clock,1100,1100),"isolated presence update");
    check(static_cast<juce::int64>(juce::JSON::parse(presence).getProperty("lease_expires_at_ms",{}))==2600,
          "updated presence lease remains 1500ms");

    {
        const auto isolated = root.getChildFile ("session-receipts");
        auto sender = identity;
        sender.dawSessionUuid = "session-a";
        pd::GuideReceipt receipt;
        receipt.state = pd::GuideRefreshState::rejected;
        receipt.groupId = "group-a";
        receipt.guideId = "guide-a";
        receipt.contentHash = juce::String::repeatedString ("a", 64);
        receipt.payloadKind = "masking";
        receipt.revision = 7;
        for (const auto* id : { "instance-a", "instance-b" })
        {
            sender.instanceId = id;
            require (pd::writePresence (isolated, sender, clock, 1000, 1000)
                     && pd::writeCapability (isolated, sender, 1000), "publish before receipt");
            const auto path = isolated.getChildFile ("ack").getChildFile (sender.instanceId + ".json");
            require (! path.exists(), "presence alone must not manufacture a failed receipt");
            require (pd::writeRejectedAcknowledgement (isolated, sender, receipt, 1000),
                     "write a scoped rejection");
        }
        for (const auto* id : { "instance-a", "instance-b" })
        {
            for (const auto* shelf : { "presence", "capability", "ack" })
            {
                const auto file = isolated.getChildFile (shelf).getChildFile (juce::String (id) + ".json");
                const auto row = juce::JSON::parse (file);
                const auto expiry = static_cast<juce::int64> (row["lease_expires_at_ms"]);
                require (expiry > 1000 && expiry <= 11000, "live producer lease must fit ten seconds");
                if (juce::String (shelf) != "ack") continue;
                require (row["version"] == "1.2" && row["instance_id"].toString() == id
                         && row["daw_session_uuid"] == sender.dawSessionUuid
                         && row["project_uuid"] == sender.projectUuid
                         && static_cast<juce::int64> (row["host_process_id"]) == 1
                         && row["guide_id"] == receipt.guideId && row["group_id"] == receipt.groupId
                         && row["content_hash"] == receipt.contentHash
                         && static_cast<juce::int64> (row["revision"]) == 7
                         && row["payload_kind"] == "masking" && row["receipt_status"] == "rejected"
                         && row["rejection_code"] == "guide_contract_rejected"
                         && row["display_status"].isVoid(), "rejection is private to the session and instance");
            }
        }
        require (pd::readLeaseMs <= 10000 && pd::unreadLeaseMs <= 10000, "bound both lease schedules");
    }
    const auto ack=destination.getChildFile("ack/guard-instance.json");
    check(ack.getParentDirectory().createDirectory().wasOk() && storage::writeText(ack,"fixture-ack"),
          "seed isolated acknowledgement deletion control");
    const auto current=presence.loadFileAsString(), cap=capability.loadFileAsString();
    if(guarded) {
        guard::ScopedFixturePolicy deny({{}, {}});
        const auto entries=guard::permittedMutationEntries();
        pd::removePresence(presence); pd::removeAcknowledgement(ack); pd::removeCapability(capability);
        check(presence.loadFileAsString()==current && capability.loadFileAsString()==cap
              && ack.loadFileAsString()=="fixture-ack","revoked lease cleanup preserves all bytes");
        check(entries==guard::permittedMutationEntries(),"revoked three-delete mutation entries zero");
    }
    pd::removePresence(presence); pd::removeAcknowledgement(ack); pd::removeCapability(capability);
    check(!presence.exists() && !ack.exists() && !capability.exists(),"authorized lease cleanup");
    std::cout << "PRE_DISPLAY_GUARD_ASSERTIONS=" << assertions << " enabled=" << guarded << '\n';
}
template<class Require> std::optional<int> preDisplayGuardStartup(int argc,char** argv,Require require) {
    const auto mode=argc==2 ? juce::String(argv[1]) : juce::String();
    const auto configured=juce::SystemStats::getEnvironmentVariable("KIRIN_HYPHA_TEST_STORAGE_ROOT",{});
    if(mode=="--guard-shipping-disabled") {
        if(!storage::write_guard::validRoot(configured)) return 78;
        const auto root=shippingDisabledFixture(require).getNonexistentChildFile("pdg",{},false);
        const auto before=storage::write_guard::permittedMutationEntries();
        require(root.createDirectory().wasOk(),"disabled guard fixture root");
        verifyPreDisplayWrites(root,require,false);
        require(before==storage::write_guard::permittedMutationEntries(),"disabled PRE writes do not enter guarded mutations");
        require(removeFixtureDirectory(root),"disabled guard fixture cleanup"); return 0;
    }
    if(!initializeStorageWriteGuard()) return 78;
    if(mode=="--guard-startup-only") return 0;
    return std::nullopt;
}
}
