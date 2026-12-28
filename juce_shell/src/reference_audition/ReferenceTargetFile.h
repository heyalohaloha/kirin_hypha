#pragma once
#include "ReferenceRuntimeV2Source.h"

namespace hypha::reference_audition
{
// Session only. Read the path through the same platform checks as a registered source.
struct TargetFile
{
    explicit TargetFile (const juce::String& path);
    enum class Check { same, changed, unreadable }; // unreadable: disconnected, removed or no permission
    Check check() const;
    bool unchanged() const { return check() == Check::same; }

    juce::File file;
    RuntimeFileRevision revision;
    bool readable;
};
}
