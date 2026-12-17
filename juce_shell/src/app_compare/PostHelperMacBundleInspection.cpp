#include "PostHelperMacBundleInspection.h"

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <Security/SecStaticCode.h>
#include <Security/SecCode.h>
#include <Security/SecRequirement.h>
#include <array>
#include <cerrno>
#include <fcntl.h>
#include <libproc.h>
#include <sys/stat.h>
#include <sys/proc_info.h>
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
bool makeProductRequirement(Cf<SecRequirementRef>& requirement) noexcept
{
    // Fixed release publisher, never an override, the DAW, or a claimed value.
    const auto publisherRequirement = CFSTR(
        "anchor apple generic and identifier \"com.kirinmastering.hypha.apphelper\""
        " and certificate leaf[subject.OU] = \"7N8BSMA684\"");
    return SecRequirementCreateWithString(publisherRequirement, kSecCSDefaultFlags, &requirement.value) == errSecSuccess
        && requirement.value;
}
bool sameChild(PostHelperSpawnIdentity expected, PostHelperSpawnIdentity observed) noexcept
{
    return expected.pid > 1 && expected.birthSeconds != 0 && expected.pid == observed.pid
        && expected.birthSeconds == observed.birthSeconds && expected.birthMicros == observed.birthMicros;
}
}

PostHelperBundleAdmission inspectPostHelperMacBundle(std::string_view expectedProductVersion) noexcept
{
    using Admission = PostHelperBundleAdmission;
    // No caller-controlled paths or executable resolution through the shell.
    constexpr std::array<const char*, 3> components { "Kirin Hypha", "APP", "HyphaAppHelper.app" };
    // Logic's sandboxed out-of-process AU host may stat / and /Library but not read /Library
    // itself, so those two are checked by metadata and the walk starts below them with no link
    // anywhere in the path (12-18: APP was hidden in Logic on Apple Silicon).
    for (const char* ancestor : { "/", "/Library" })
    {
        struct stat info {};
        if (::lstat(ancestor, &info) != 0 || info.st_uid != 0 || (info.st_mode & (S_IWGRP | S_IWOTH)) != 0
            || ! S_ISDIR(info.st_mode))
            return Admission::unexpectedLocation;
    }
    Fd location(::open("/Library/Application Support", O_RDONLY | O_DIRECTORY | O_NOFOLLOW_ANY | O_CLOEXEC));
    if (location.value < 0)
        return errno == ENOENT ? Admission::missing : Admission::unexpectedLocation;
    if (! rootControlled(location.value, true))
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

    Cf<SecRequirementRef> releaseRequirement;
    if (! makeProductRequirement(releaseRequirement))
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
            releaseRequirement.value) != errSecSuccess)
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
    // Old QA helpers have no product-mode contract. Never try their
    // private QA arguments as a fallback.
    const auto protocol = CFDictionaryGetValue(info, CFSTR("KirinHyphaProductControlProtocol"));
    int versionNumber = 0;
    if (! protocol || CFGetTypeID(protocol) != CFNumberGetTypeID()
        || CFNumberIsFloatType(static_cast<CFNumberRef>(protocol))
        || ! CFNumberGetValue(static_cast<CFNumberRef>(protocol), kCFNumberIntType, &versionNumber)
        || versionNumber != 1)
        return Admission::missingProductProtocol;
    return Admission::verified;
}

PostHelperSpawnIdentity readPostHelperSpawnIdentity(int spawnedPid) noexcept
{
    if (spawnedPid <= 1 || spawnedPid == ::getpid())
        return {};
    struct proc_bsdinfo info {};
    const auto count = ::proc_pidinfo(spawnedPid, PROC_PIDTBSDINFO, 0, &info, static_cast<int>(sizeof(info)));
    if (count != static_cast<int>(sizeof(info))
        || info.pbi_pid != static_cast<std::uint32_t>(spawnedPid)
        || info.pbi_ppid != static_cast<std::uint32_t>(::getpid())
        || info.pbi_uid != ::geteuid() || info.pbi_start_tvsec == 0 || info.pbi_start_tvusec >= 1000000)
        return {};
    return {spawnedPid, info.pbi_start_tvsec, static_cast<std::uint32_t>(info.pbi_start_tvusec)};
}

bool verifyRunningPostHelper(PostHelperSpawnIdentity expectedChild) noexcept
{
    if (! sameChild(expectedChild, readPostHelperSpawnIdentity(expectedChild.pid)))
        return false;
    const Cf<CFNumberRef> pid(CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &expectedChild.pid));
    if (! pid.value)
        return false;
    const void* keys[] {kSecGuestAttributePid};
    const void* values[] {pid.value};
    const Cf<CFDictionaryRef> attributes(CFDictionaryCreate(kCFAllocatorDefault, keys, values, 1,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    if (! attributes.value)
        return false;
    Cf<SecCodeRef> child;
    Cf<SecRequirementRef> requirement;
    if (SecCodeCopyGuestWithAttributes(nullptr, attributes.value, kSecCSDefaultFlags, &child.value)
            != errSecSuccess
        || ! child.value || ! makeProductRequirement(requirement)
        || SecCodeCheckValidity(child.value, kSecCSDefaultFlags, requirement.value) != errSecSuccess)
        return false;
    // The PID alone is not identity, even inside an anonymous socket pair.
    return sameChild(expectedChild, readPostHelperSpawnIdentity(expectedChild.pid));
}
}
#endif
