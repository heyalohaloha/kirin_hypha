#pragma once
#include "../src/reference_audition/ReferenceTargetService.h"

inline void verifySavedTargetOrder (hypha::reference_audition::TargetCollection collection, int capacity)
{
    namespace target = hypha::reference_audition;
    // The saved form stays version 1 in the order added: a Hypha that kept eight reads the first eight.
    juce::XmlElement full ("KirinHyphaState");
    collection.selected = collection.items.back().id;
    collection.write (full);
    const auto* saved = full.getChildByName ("MeasuredTargets");
    require (saved != nullptr && saved->getIntAttribute ("version") == 1 && saved->getNumChildElements() == capacity
        && saved->getChildElement (0)->getStringAttribute ("id") == collection.items.front().id,
        "sixteen targets save in the order added under the same version");
    const auto restored = target::TargetCollection::read (full);
    require (restored.items.size() == static_cast<size_t> (capacity) && restored.selected == collection.selected
        && restored.items.back().id == collection.items.back().id, "sixteen targets and the chosen one restore");
}

inline void verifyTargetNoticeExpiry()
{
    namespace target = hypha::reference_audition;
    double now = 1000.0;
    target::TargetService timed ({}, {}, [&] { return now; });
    timed.report ("FILE UNREADABLE");
    require (timed.snapshot().issue == "FILE UNREADABLE", "an explicit failure is initially visible");
    now += 29999.0;
    require (timed.snapshot().issue.isNotEmpty(), "the failure remains readable before its deadline");
    now += 1.0;
    require (timed.snapshot().issue.isEmpty(), "the failure expires without a sleep or another user action");
    timed.report ("MEASUREMENT DID NOT START");
    now += 29999.0;
    require (timed.snapshot().issue == "MEASUREMENT DID NOT START", "a start failure stays as long as other failures");
}
