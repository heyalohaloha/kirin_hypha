#include "LoadedBundleProof.h"

#include <AudioToolbox/AudioComponent.h>
#include <CommonCrypto/CommonDigest.h>
#include <CoreFoundation/CoreFoundation.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>

namespace hypha::validation
{
namespace
{
std::string resolved (const std::string& path)
{
    char buffer[PATH_MAX] {};
    return realpath (path.c_str(), buffer) != nullptr ? std::string (buffer) : std::string();
}

bool inside (const std::string& file, const std::string& bundle)
{
    return ! bundle.empty() && file.rfind (bundle + "/", 0) == 0;
}

std::string text (CFTypeRef value)
{
    char buffer[1024] {};
    if (value == nullptr || CFGetTypeID (value) != CFStringGetTypeID()
        || ! CFStringGetCString (static_cast<CFStringRef> (value), buffer, sizeof (buffer), kCFStringEncodingUTF8))
        return {};
    return buffer;
}

CFBundleRef openBundle (const std::string& path)
{
    const auto url = CFURLCreateFromFileSystemRepresentation (
        nullptr, reinterpret_cast<const UInt8*> (path.data()), static_cast<CFIndex> (path.size()), true);
    if (url == nullptr) return nullptr;
    const auto bundle = CFBundleCreate (nullptr, url);
    CFRelease (url);
    return bundle;
}

OSType code (const std::string& value)
{
    OSType result = 0;
    for (const unsigned char c : value) result = (result << 8) | c;
    return result;
}
} // namespace

LoadedBundle registerAudioUnitFromBundle (const std::string& path)
{
    const auto bundle = openBundle (path);
    if (bundle == nullptr) return { {}, "cannot open bundle " + path };
    const auto list = CFBundleGetValueForInfoDictionaryKey (bundle, CFSTR ("AudioComponents"));
    if (list == nullptr || CFGetTypeID (list) != CFArrayGetTypeID()
        || CFArrayGetCount (static_cast<CFArrayRef> (list)) != 1)
        return { {}, "Info.plist does not list one AudioComponent: " + path };
    const auto entry = static_cast<CFDictionaryRef> (CFArrayGetValueAtIndex (static_cast<CFArrayRef> (list), 0));
    const auto type = text (CFDictionaryGetValue (entry, CFSTR ("type")));
    const auto subtype = text (CFDictionaryGetValue (entry, CFSTR ("subtype")));
    const auto factoryName = text (CFDictionaryGetValue (entry, CFSTR ("factoryFunction")));
    int version = 0;
    if (const auto number = CFDictionaryGetValue (entry, CFSTR ("version")))
        CFNumberGetValue (static_cast<CFNumberRef> (number), kCFNumberIntType, &version);
    if (type.size() != 4 || subtype.size() != 4 || factoryName.empty())
        return { {}, "AudioComponent entry is incomplete: " + path };
    if (! CFBundleLoadExecutable (bundle)) return { {}, "cannot load executable of " + path };
    const auto name = CFStringCreateWithCString (nullptr, factoryName.c_str(), kCFStringEncodingUTF8);
    const auto factory = CFBundleGetFunctionPointerForName (bundle, name);
    CFRelease (name);
    if (factory == nullptr) return { {}, "factory function missing: " + factoryName };
    Dl_info info {};
    if (dladdr (factory, &info) == 0 || info.dli_fname == nullptr
        || ! inside (resolved (info.dli_fname), resolved (path)))
        return { {}, "factory function is not from the given bundle: "
                     + std::string (info.dli_fname != nullptr ? info.dli_fname : "?") };
    AudioComponentDescription description {};
    description.componentType = code (type);
    description.componentSubType = code (subtype);
    description.componentManufacturer = code ("KtsT");
    const auto label = CFStringCreateWithCString (
        nullptr, ("KirinTest: " + subtype).c_str(), kCFStringEncodingUTF8);
    const auto component = AudioComponentRegister (
        &description, label, static_cast<UInt32> (version),
        reinterpret_cast<AudioComponentFactoryFunction> (factory));
    CFRelease (label);
    // The bundle stays loaded for the life of the process: the registration points into it.
    if (component == nullptr) return { {}, "in-process registration failed: " + path };
    const auto kind = type == "aumf" || type == "aufx" ? "Effects/" : "";
    return { "AudioUnit:" + std::string (kind) + type + "," + subtype + ",KtsT", {} };
}

std::string verifyLoadedImages (const std::string& path, const std::string& allowed)
{
    std::vector<std::string> roots;
    for (size_t first = 0; first < allowed.size();)
    {
        auto last = allowed.find ('\n', first);
        if (last == std::string::npos) last = allowed.size();
        if (last > first) roots.push_back (resolved (allowed.substr (first, last - first)));
        first = last + 1;
    }
    bool found = false;
    const auto wanted = resolved (path);
    for (uint32_t index = 0; index < _dyld_image_count(); ++index)
    {
        const auto* name = _dyld_get_image_name (index);
        if (name == nullptr) continue;
        const auto image = resolved (name);
        if (inside (image, wanted)) found = true;
        if (image.find ("Kirin Hypha P") == std::string::npos) continue;
        bool given = false;
        for (const auto& root : roots) given = given || inside (image, root);
        if (! given) return "another copy of the plug-in is loaded: " + image;
    }
    return found ? std::string() : "no loaded image comes from " + path;
}

std::string describeBundle (const std::string& path)
{
    const auto bundle = openBundle (path);
    if (bundle == nullptr) return path + " (cannot open)";
    const auto version = text (CFBundleGetValueForInfoDictionaryKey (bundle, CFSTR ("CFBundleShortVersionString")));
    char executable[PATH_MAX] {};
    if (const auto url = CFBundleCopyExecutableURL (bundle))
    {
        CFURLGetFileSystemRepresentation (url, true, reinterpret_cast<UInt8*> (executable), sizeof (executable));
        CFRelease (url);
    }
    CFRelease (bundle);
    CC_SHA256_CTX context;
    CC_SHA256_Init (&context);
    std::ifstream file (executable, std::ios::binary);
    std::vector<char> block (1 << 16);
    while (file.read (block.data(), static_cast<std::streamsize> (block.size())) || file.gcount() > 0)
        CC_SHA256_Update (&context, block.data(), static_cast<CC_LONG> (file.gcount()));
    unsigned char digest[CC_SHA256_DIGEST_LENGTH] {};
    CC_SHA256_Final (digest, &context);
    char hex[9] {};
    std::snprintf (hex, sizeof (hex), "%02x%02x%02x%02x", digest[0], digest[1], digest[2], digest[3]);
    const auto slash = path.find_last_of ('/');
    const auto parent = slash == std::string::npos ? slash : path.find_last_of ('/', slash - 1);
    return path.substr (parent == std::string::npos ? 0 : parent + 1)
         + " version " + version + " sha256 " + hex;
}
} // namespace hypha::validation
