#pragma once

#include <string>

#include "../src/reference_audition/ReferenceVersionReattachIntent.h"
#include "../src/reference_audition/ReferenceVersionMountProbe.h"

// Policy-level check, not evidence that the controller or the DAW resumed audio.
inline void testReferenceVersionReattachIntent()
{
    using Intent = hypha::reference_audition::ReferenceVersionReattachIntent;
    using namespace std::chrono_literals;
    const auto start = Intent::Clock::time_point {} + 10s;
    const auto hash = [](char c) { return juce::String (std::string (64, c)); };
    const Intent::Identity old { "entry", "work", "recording", "version",
                                 hash ('a'), hash ('b'), "device-1", { 48000, 2, 144000 } };
    auto state = Intent::begin (old, 7, 1010, start);
    require (state.has_value(), "a verified selection can retain intent");
    require (state->waiting (7, start + 119s), "the wait survives stop, seek or a repeated poll");
    require (!state->mayPrepare (old, 7, 1012, start + 20s),
             "deletion and undo while the media stays online are not physical evidence");
    const hypha::reference_audition::ReferenceMountObservation mounted { "/Volumes/Original", "3:2" };
    require (mounted.stillMountedAt ("/Volumes/Original", "3:9"), "occupied mount path does not establish absence");
    require (mounted.stillMountedAt ("/Volumes/Moved", "3:2"), "moving a live filesystem is not absence");
    require (!mounted.stillMountedAt ("/Volumes/Other", "3:9"), "an unrelated filesystem is not the original");
    const hypha::reference_audition::ReferenceMountObservation previousDrive { "E:/", "volume-original" };
    using hypha::reference_audition::windowsReattachMountReused;
    require (!windowsReattachMountReused(previousDrive,false,"volume-other")
        && !windowsReattachMountReused(previousDrive,true,"VOLUME-ORIGINAL"),
        "incomplete enumeration or unchanged volume is not removal evidence");
    require (windowsReattachMountReused(previousDrive,true,"volume-other"),
        "completed enumeration and reused original letter confirms original media departed");
    state->evidence = Intent::MediaEvidence::physicallyUnavailable;
    require (state->mayPrepare (old, 7, 1012, start + 20s),
             "positively observed absence permits fresh validation on the same device");
    state->evidence = Intent::MediaEvidence::remountedDevice;
    require (!state->mayPrepare (old, 7, 1012, start + 20s), "same device is not a remount");
    auto receiptWithDifferentDevice = old;
    receiptWithDifferentDevice.device = "receipt-only";
    state->remountedDevice = old.device;
    require (!state->mayPrepare (receiptWithDifferentDevice, 7, 1012, start + 20s),
             "a different receipt with the same verified live device is not a remount");
    state->remountedDevice = "device-2";
    auto restored = old;
    restored.device = "device-2";
    require (state->mayPrepare (restored, 7, 1012, start + 20s), "same content can be reverified");
    require (!state->mayPrepare (restored, 7, 1010, start + 20s), "published revision must advance");
    require (!state->mayPrepare (restored, 8, 1012, start + 20s), "new user selection cancels it");
    require (!state->mayPrepare (restored, 7, 1012, start + 120s), "hard deadline never extends");
    restored.fileSha = hash ('d');
    require (!state->mayPrepare (restored, 7, 1012, start + 20s),
             "same Version/PCM with substituted file bytes cannot adopt old gain");
    restored.fileSha = old.fileSha;
    restored.pcmSha = hash ('c');
    require (!state->mayPrepare (restored, 7, 1012, start + 20s), "different PCM cannot adopt old gain");
    restored.pcmSha = old.pcmSha;
    restored.version = "other-version";
    require (!state->mayPrepare (restored, 7, 1012, start + 20s), "different logical Version never resumes");
}
