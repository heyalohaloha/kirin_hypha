#include "PostHelperMacBundleInspection.h"

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <Security/SecStaticCode.h>
#include <Security/SecCode.h>
#include <array>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace hypha::app_compare
{
namespace
{
struct Fd final
{
    int value = -1;

    explicit Fd(int requested = -1) noexcept : value(requested) {}
    ~Fd() { if (value >= 0) ::close(value); }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    void replace(int requested) noexcept
    {
        if (value >= 0) ::close(value);
        value = requested;
    }
};

template<typename CFObject>
struct Cf final
{
    CFObject value = nullptr;

    explicit Cf(CFObject requested = nullptr) noexcept : value(requested) {}
    ~Cf() { if (value) CFRelease(value); }
    Cf(const Cf&) = delete;
    Cf& operator=(const Cf&) = delete;
};

bool rootControlled(int fd, bool directory) noexcept
{
    struct stat info {};
    return ::fstat(fd, &info) == 0 && info.st_uid == 0
        && (info.st_mode & (S_IWGRP | S_IWOTH)) == 0
        && (directory ? S_ISDIR(info.st_mode)
                      : S_ISREG(info.st_mode) && (info.st_mode & S_IXUSR) != 0);
}
bool stringMatches(CFTypeRef object, CFStringRef expected) noexcept
{
    return object && expected && CFGetTypeID(object) == CFStringGetTypeID()
        && CFEqual(object, expected);
}
}

PostHelperBundleAdmission inspectPostHelperMacBundle(std::string_view expectedProductVersion,
                                                    SecRequirementRef releaseRequirement) noexcept
{
    using Admission = PostHelperBundleAdmission;
    // No caller-controlled paths or executable resolution through the shell.
    constexpr std::array<const char*, 5> components {
        "Library", "Application Support", "Kirin Hypha", "APP", "HyphaAppHelper.app"
    };
    Fd location(::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (location.value < 0 || ! rootControlled(location.value, true))
        return Admission::unexpectedLocation;
    for (auto component : components)
    {
        const auto fd = ::openat(location.value, component,
                                 O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0)
            return errno == ENOENT ? Admission::missing : Admission::unexpectedLocation;
        location.replace(fd);
        if (! rootControlled(location.value, true))
            return Admission::unexpectedLocation;
    }

    const Fd contents(::openat(location.value, "Contents",
                              O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (contents.value < 0 || ! rootControlled(contents.value, true))
        return Admission::unexpectedLocation;
    const Fd macos(::openat(contents.value, "MacOS",
                           O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (macos.value < 0 || ! rootControlled(macos.value, true))
        return Admission::unexpectedLocation;
    const Fd executable(::openat(macos.value, postHelperExecutableName.data(),
                                 O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
    if (executable.value < 0 || ! rootControlled(executable.value, false))
        return Admission::unexpectedLocation;

    if (! releaseRequirement)
        return Admission::unverifiedCode;
    if (expectedProductVersion.empty() || expectedProductVersion.size() > 64)
        return Admission::incompatibleVersion;

    const Cf<CFURLRef> url(CFURLCreateFromFileSystemRepresentation(
        kCFAllocatorDefault, reinterpret_cast<const UInt8*>(postHelperBundlePath.data()),
        static_cast<CFIndex>(postHelperBundlePath.size()), true));
    Cf<SecStaticCodeRef> code;
    if (! url.value || SecStaticCodeCreateWithPath(url.value, kSecCSDefaultFlags, &code.value) != errSecSuccess
        || ! code.value
        || SecStaticCodeCheckValidity(code.value,
            static_cast<SecCSFlags>(kSecCSStrictValidate | kSecCSCheckAllArchitectures),
            releaseRequirement) != errSecSuccess)
        return Admission::unverifiedCode;

    Cf<CFDictionaryRef> signing;
    if (SecCodeCopySigningInformation(code.value, kSecCSSigningInformation, &signing.value) != errSecSuccess
        || ! signing.value)
        return Admission::unverifiedCode;
    const auto sealed = CFDictionaryGetValue(signing.value, kSecCodeInfoPList);
    if (! sealed || CFGetTypeID(sealed) != CFDictionaryGetTypeID())
        return Admission::unverifiedCode;
    const auto info = static_cast<CFDictionaryRef>(sealed);
    const auto expectedId = CFSTR("com.kirinmastering.hypha.apphelper");
    if (! stringMatches(CFDictionaryGetValue(signing.value, kSecCodeInfoIdentifier), expectedId)
        || ! stringMatches(CFDictionaryGetValue(info, kCFBundleIdentifierKey), expectedId)
        || ! stringMatches(CFDictionaryGetValue(info, kCFBundleExecutableKey), CFSTR("HyphaAppHelper")))
        return Admission::wrongIdentity;
    const Cf<CFStringRef> version(CFStringCreateWithBytes(kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(expectedProductVersion.data()),
        static_cast<CFIndex>(expectedProductVersion.size()), kCFStringEncodingUTF8, false));
    if (! stringMatches(CFDictionaryGetValue(info, CFSTR("CFBundleShortVersionString")), version.value))
        return Admission::incompatibleVersion;
    return Admission::verified;
}
}
#endif
