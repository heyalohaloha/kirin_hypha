#pragma once

#include <string_view>

namespace hypha::app_compare
{
// Product ABI shared with the signed installer. Do not search PATH, the
// user's Library, Launch Services or old QA folders for a replacement.
inline constexpr std::string_view postHelperBundlePath =
    "/Library/Application Support/Kirin Hypha/APP/HyphaAppHelper.app";
inline constexpr std::string_view postHelperBundleId = "com.kirinmastering.hypha.apphelper";
inline constexpr std::string_view postHelperExecutableName = "HyphaAppHelper";

enum class PostHelperBundleAdmission
{
    verified, missing, unexpectedLocation, wrongIdentity, incompatibleVersion, unverifiedCode, missingProductProtocol
};

// The macOS launch owner must collect this evidence using no-link path
// validation and OS signature verification against the product requirement.
// Values returned by the helper or an unsigned plist are not that evidence.
struct PostHelperBundleEvidence
{
    std::string_view canonicalBundlePath, verifiedBundleId, executableName, bundleVersion;
    bool present = false;
    bool ownerVerifiedPathWithoutLinks = false;
    bool ownerVerifiedProductCode = false;
};

constexpr PostHelperBundleAdmission admitPostHelperBundle(PostHelperBundleEvidence evidence,
                                                        std::string_view expectedProductVersion) noexcept
{
    using Admission = PostHelperBundleAdmission;
    if (! evidence.present)
        return Admission::missing;
    if (! evidence.ownerVerifiedPathWithoutLinks || evidence.canonicalBundlePath != postHelperBundlePath)
        return Admission::unexpectedLocation;
    if (evidence.verifiedBundleId != postHelperBundleId || evidence.executableName != postHelperExecutableName)
        return Admission::wrongIdentity;
    if (expectedProductVersion.empty() || evidence.bundleVersion != expectedProductVersion)
        return Admission::incompatibleVersion;
    if (! evidence.ownerVerifiedProductCode)
        return Admission::unverifiedCode;
    return Admission::verified;
}
}
