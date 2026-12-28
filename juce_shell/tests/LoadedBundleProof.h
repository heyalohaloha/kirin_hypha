// Proves that the code under test is the file the test was given, on macOS.
#pragma once

#include <string>

namespace hypha::validation
{
struct LoadedBundle
{
    std::string identifier; // "AudioUnit:Effects/aufx,xxxx,KtsT"; empty for a non-AU bundle
    std::string failure;    // empty on success
};

// Registers the component's own factory inside this process only, under a test manufacturer code,
// so an installed Audio Unit with the same identity can never stand in for the bundle at `path`.
LoadedBundle registerAudioUnitFromBundle (const std::string& path);

// Fails unless the bundle at `path` is a loaded image and no other Kirin Hypha plug-in image is.
// `allowed` holds every bundle path given to the test, one per line.
std::string verifyLoadedImages (const std::string& path, const std::string& allowed);

// "<last two path parts> version <v> sha256 <first 8>" of the bundle's executable.
std::string describeBundle (const std::string& path);
} // namespace hypha::validation
