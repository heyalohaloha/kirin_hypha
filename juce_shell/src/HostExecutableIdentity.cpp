#include "HostExecutableIdentity.h"

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <winver.h>
#elif JUCE_MAC
 #include <sys/sysctl.h>
 #include <CoreFoundation/CoreFoundation.h>
#endif

#include <array>

namespace hypha::host_identity
{
namespace
{
#if JUCE_WINDOWS
juce::String fileVersionString (const juce::File& executable)
{
    const auto path = executable.getFullPathName();
    DWORD unused = 0;
    const auto bytes = GetFileVersionInfoSizeW (path.toWideCharPointer(), &unused);
    // Absent, conflicting or truncated metadata must fail closed. No fixed
    // version fallback: e.g. 8.1.2.0 cannot identify Studio Pro build 113407.
    if (bytes == 0 || bytes > 1024 * 1024) return {};
    juce::HeapBlock<char> data (bytes);
    if (! GetFileVersionInfoW (path.toWideCharPointer(), 0, bytes, data.get())) return {};
    struct Translation { WORD language, codepage; };
    void* raw = nullptr;
    UINT length = 0;
    if (! VerQueryValueW (data.get(), L"\\VarFileInfo\\Translation", &raw, &length)
        || raw == nullptr || length == 0 || length % sizeof (Translation) != 0
        || length / sizeof (Translation) > 128) return {};
    const auto* translations = static_cast<const Translation*> (raw);
    juce::String result;
    for (UINT i = 0; i < length / sizeof (Translation); ++i)
    {
        const auto key = juce::String::formatted ("\\StringFileInfo\\%04x%04x\\FileVersion",
            static_cast<unsigned> (translations[i].language),
            static_cast<unsigned> (translations[i].codepage));
        void* text = nullptr;
        UINT characters = 0;
        if (! VerQueryValueW (data.get(), key.toWideCharPointer(), &text, &characters)
            || text == nullptr || characters < 2 || characters > 128) return {};
        const auto* wide = static_cast<const wchar_t*> (text);
        if (wide[characters - 1] != L'\0') return {};
        const juce::String version (wide, static_cast<int> (characters - 1));
        if (version.isEmpty() || version.length() != static_cast<int> (characters - 1)
            || (result.isNotEmpty() && result != version)) return {};
        result = version;
    }
    return result;
}
#endif
}

Identity read (const juce::File& executable)
{
    if (! executable.existsAsFile()) return {};
    Identity identity { executable.getFileNameWithoutExtension(), {}, {} };
   #if JUCE_MAC
    // hostApplicationPath is Contents/MacOS/<executable>, not the .app path.
    // Keep the executable name: app folders may be renamed ("Studio Pro 8.app").
    const auto macos = executable.getParentDirectory();
    const auto contents = macos.getParentDirectory();
    const auto app = contents.getParentDirectory();
    if (macos.getFileName() == "MacOS" && contents.getFileName() == "Contents"
        && app.hasFileExtension ("app") && app.isDirectory())
        identity.version = app.getVersion();
    identity.fileVersion = identity.version;
   #elif JUCE_WINDOWS
    identity.version = fileVersionString (executable);
    // Pro Tools' textual resource has a trailing quote in both observed builds.
    // Do not trim it or reinterpret either fact. Its AAX certificate uses the
    // exact fixed version; Studio Pro's VST3 certificate uses the complete text.
    identity.fileVersion = executable.getVersion();
   #endif
    return identity;
}

Identity current()
{
    return read (juce::File::getSpecialLocation (juce::File::hostApplicationPath));
}

namespace
{
juce::String measureOsBuild()
{
   #if JUCE_MAC
    std::array<char, 128> build {};
    auto size = build.size();
    if (sysctlbyname ("kern.osversion", build.data(), &size, nullptr, 0) != 0
        || size < 2 || size > build.size() || build[size - 1] != '\0') return {};
    return "macOS " + juce::String::fromUTF8 (build.data(), static_cast<int> (size - 1));
   #elif JUCE_WINDOWS
    const auto ntdll = GetModuleHandleW (L"ntdll.dll");
    using GetNativeVersion = LONG (WINAPI*) (OSVERSIONINFOW*);
    const auto getVersion = ntdll == nullptr ? nullptr
        : reinterpret_cast<GetNativeVersion> (GetProcAddress (ntdll, "RtlGetVersion"));
    OSVERSIONINFOW version {};
    version.dwOSVersionInfoSize = sizeof (version);
    DWORD update = 0, size = sizeof (update);
    if (getVersion == nullptr || getVersion (&version) != 0 || version.dwBuildNumber == 0
        || RegGetValueW (HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                         L"UBR", RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, nullptr, &update, &size)
            != ERROR_SUCCESS
        || size != sizeof (update)) return {};
    return "Windows " + juce::String (static_cast<int> (version.dwMajorVersion))
        + "." + juce::String (static_cast<int> (version.dwMinorVersion))
        + "." + juce::String (static_cast<int> (version.dwBuildNumber))
        + "." + juce::String (static_cast<int> (update));
   #else
    return {};
   #endif
}

#if JUCE_MAC
juce::File containingApp (const juce::File& executable)
{
    const auto macos = executable.getParentDirectory();
    const auto contents = macos.getParentDirectory();
    const auto app = contents.getParentDirectory();
    return macos.getFileName() == "MacOS" && contents.getFileName() == "Contents"
        && app.hasFileExtension ("app") && app.isDirectory() ? app : juce::File {};
}

juce::String bundleVersion (const juce::File& app)
{
    const auto path = app.getFullPathName();
    auto* url = CFURLCreateFromFileSystemRepresentation (kCFAllocatorDefault,
        reinterpret_cast<const UInt8*> (path.toRawUTF8()),
        static_cast<CFIndex> (path.getNumBytesAsUTF8()), true);
    if (url == nullptr) return {};
    auto* bundle = CFBundleCreate (kCFAllocatorDefault, url);
    CFRelease (url);
    if (bundle == nullptr) return {};
    const auto valueFor = [bundle] (CFStringRef key) {
        const auto value = CFBundleGetValueForInfoDictionaryKey (bundle, key);
        std::array<char, 256> chars {};
        if (value == nullptr || CFGetTypeID (value) != CFStringGetTypeID()
            || ! CFStringGetCString (static_cast<CFStringRef> (value),
                                      chars.data(), static_cast<CFIndex> (chars.size()), kCFStringEncodingUTF8))
            return juce::String {};
        return juce::String::fromUTF8 (chars.data());
    };
    const auto display = valueFor (CFSTR ("CFBundleShortVersionString"));
    const auto build = valueFor (CFSTR ("CFBundleVersion"));
    CFRelease (bundle);
    if (display.isEmpty() || build.isEmpty()) return {};
    return display + " / build " + build;
}
#endif

juce::String measureProcessArchitecture()
{
   #if defined(_M_ARM64EC)
    return "arm64ec";
   #elif defined(__arm64__) || defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
   #elif defined(__x86_64__) || defined(_M_X64)
    return "x86_64";
   #else
    return {};
   #endif
}
}

#if JUCE_MAC
juce::String measuredVersion (const juce::File& executable)
{
    const auto app = containingApp (executable);
    if (app == juce::File {}) return {};
    const auto own = bundleVersion (app);
    if (! own.contains ("${")) return own;
    // Bitwig 6.1.4 hosts plug-ins in a helper app inside its own bundle, and ships
    // that helper with the template still in place. The enclosing app has the number.
    const auto enclosing = containingApp (app);
    const auto version = enclosing == juce::File {} ? juce::String {} : bundleVersion (enclosing);
    return version.isEmpty() || version.contains ("${") ? own : version;
}
#endif

MeasureIdentity currentForMeasure (bool aax)
{
   #ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
    if (measureIdentityForTest != nullptr) return *measureIdentityForTest;
   #endif
    const auto executable = juce::File::getSpecialLocation (juce::File::hostApplicationPath);
    const auto native = read (executable);
   #if JUCE_MAC
    juce::ignoreUnused (aax);
    const auto completeVersion = measuredVersion (executable);
   #else
    const auto completeVersion = aax ? native.fileVersion : native.version;
   #endif
    return { measureOsBuild(), measureProcessArchitecture(), native.name, completeVersion };
}
}
