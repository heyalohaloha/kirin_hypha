#include "HyphaUiPreferences.h"
#include "HyphaPreferenceFileLock.h"
#include "AtomicFile.h"
#include "KirinTestStorage.h"
#include <utility>

namespace hypha::ui_preferences
{
namespace
{
constexpr auto kHeader = "KIRIN_HYPHA_UI_PREFERENCES_V1";

juce::StringArray settingLines (const juce::File& file)
{
    if (! file.existsAsFile())
        return {};
    juce::StringArray lines;
    lines.addLines (file.loadFileAsString());
    if (lines.isEmpty() || lines[0].trim() != kHeader)
        return {};
    lines.remove (0);
    lines.removeEmptyStrings();
    return lines;
}
}

juce::File defaultFile()
{
    // A test that sets its own storage root keeps the screen settings there too (as the BLIND image's
    // settings do), so a test never reads or writes the user's language, hover help or footer choice.
    if (const auto test = storage::testPluginDataRoot())
        return test->getParentDirectory().getParentDirectory().getChildFile ("Kirin/Kirin Hypha/ui-preferences.txt");
    auto root = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    root = root.getChildFile ("Application Support");
   #endif
    return root.getChildFile ("Kirin")
               .getChildFile ("Kirin Hypha")
               .getChildFile ("ui-preferences.txt");
}

juce::String read (const juce::File& file, const juce::String& key)
{
    for (const auto& line : settingLines (file))
        if (line.upToFirstOccurrenceOf ("=", false, false).trim() == key)
            return line.fromFirstOccurrenceOf ("=", false, false).trim();
    return {};
}

static bool watchViewEnabledInBytes (const juce::MemoryBlock& bytes)
{
    juce::StringArray lines;
    lines.addLines (juce::String::createStringFromData (bytes.getData(), static_cast<int> (bytes.getSize())));
    if (lines.isEmpty() || lines[0].trim() != kHeader) return false;
    bool seen = false, enabled = false;
    for (int i = 1; i < lines.size(); ++i)
    {
        const auto& line = lines.getReference (i);
        if (line.upToFirstOccurrenceOf ("=", false, false).trim() != watchViewKey) continue;
        if (seen) return false;
        seen = true;
        enabled = line.fromFirstOccurrenceOf ("=", false, false).trim() == "on";
    }
    return seen && enabled;
}

bool sharedWatchViewEnabled()
{
    // One complete snapshot of the existing setting; no settings write and no fallback.
    auto stream = defaultFile().createInputStream();
    if (! stream || ! stream->openedOk()) return false;
    const auto size = stream->getTotalLength();
    if (size <= 0 || size > 16384) return false;
    juce::MemoryBlock bytes (static_cast<std::size_t> (size));
    return stream->read (bytes.getData(), static_cast<int> (size)) == size
        && stream->isExhausted() && watchViewEnabledInBytes (bytes);
}

#if JUCE_MAC
struct WatchPermissionStamp
{
    explicit WatchPermissionStamp (const juce::String& path)
        : fd (::open (path.toRawUTF8(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)) {}
    ~WatchPermissionStamp() { if (fd >= 0) ::close (fd); }
    WatchPermissionStamp (const WatchPermissionStamp&) = delete;
    WatchPermissionStamp& operator= (const WatchPermissionStamp&) = delete;
    const int fd;
    struct stat observed {};
};

struct WatchPermissionReadLease
{
    explicit WatchPermissionReadLease (const juce::File& file) : lock (file, FileLock::TryReader {}) {}
    FileLock lock;
};

static bool sameWatchPermissionFile (const struct stat& a, const struct stat& b)
{
    return S_ISREG (a.st_mode) && S_ISREG (b.st_mode) && a.st_nlink == 1 && b.st_nlink == 1
        && a.st_uid == ::geteuid() && b.st_uid == a.st_uid && a.st_dev == b.st_dev && a.st_ino == b.st_ino
        && a.st_size == b.st_size && a.st_mtimespec.tv_sec == b.st_mtimespec.tv_sec
        && a.st_mtimespec.tv_nsec == b.st_mtimespec.tv_nsec
        && a.st_ctimespec.tv_sec == b.st_ctimespec.tv_sec && a.st_ctimespec.tv_nsec == b.st_ctimespec.tv_nsec;
}
#endif

std::shared_ptr<WatchPermissionReadLease> holdWatchPermission (std::shared_ptr<const WatchPermissionStamp>& stamp)
{
   #if JUCE_MAC
    const auto file = defaultFile();
    auto lease = std::make_shared<WatchPermissionReadLease> (file);
    if (! lease->lock.acquired()) return {};
    const auto path = file.getFullPathName();
    if (! stamp)
    {
        auto pinned = std::make_shared<WatchPermissionStamp> (path);
        if (pinned->fd < 0 || ::fstat (pinned->fd, &pinned->observed) != 0) return {};
        stamp = std::move (pinned);
    }
    struct stat current {};
    const auto size = stamp->observed.st_size;
    if (size <= 0 || size > 16384 || ::lstat (path.toRawUTF8(), &current) != 0
        || ! sameWatchPermissionFile (stamp->observed, current))
        return {};
    juce::MemoryBlock bytes (static_cast<std::size_t> (size));
    if (::pread (stamp->fd, bytes.getData(), bytes.getSize(), 0) != size
        || ::fstat (stamp->fd, &current) != 0 || ! sameWatchPermissionFile (stamp->observed, current)
        || ! watchViewEnabledInBytes (bytes))
        return {};
    return lease;
   #else
    juce::ignoreUnused (stamp);
    return {};
   #endif
}

bool write (const juce::File& file, const juce::String& key, const juce::String& value)
{
    if (file.getParentDirectory().createDirectory().failed())
        return false;

    static juce::CriticalSection mergeLock;
    const juce::ScopedLock guard (mergeLock);
    FileLock processLock (file);
    if (! processLock.acquired()) return false;
    auto lines = settingLines (file);
    bool replaced = false;
    for (auto& line : lines)
        if (line.upToFirstOccurrenceOf ("=", false, false).trim() == key)
        {
            line = key + "=" + value;
            replaced = true;
        }
    if (! replaced)
        lines.add (key + "=" + value);

    const auto text = juce::String (kHeader) + "\n" + lines.joinIntoString ("\n") + "\n";
    return hypha::storage::writeText (file, text, false, false, "\n");
}
}

namespace hypha
{
namespace
{
constexpr auto kLanguageKey = "language";
constexpr juce::uint32 kRefreshIntervalMs = 1000u;

juce::String code (i18n::Language language)
{
    return language == i18n::Language::japanese ? "ja" : "en";
}
}

LanguagePreference::LanguagePreference (juce::File storageFile, juce::String systemDisplayLanguage)
    : file (std::move (storageFile)),
      systemLanguage (i18n::languageForSystem (systemDisplayLanguage)),
      cachedLanguage (systemLanguage)
{
}

LanguagePreference& LanguagePreference::shared()
{
    static LanguagePreference preference (ui_preferences::defaultFile(),
                                          juce::SystemStats::getDisplayLanguage());
    return preference;
}

i18n::Language LanguagePreference::language()
{
    const juce::ScopedLock lock (stateLock);
    const auto now = juce::Time::getApproximateMillisecondCounter();
    if (! sessionOverride && (! haveRead || now - lastRefreshMs >= kRefreshIntervalMs))
    {
        refreshUnlocked();
        lastRefreshMs = now;
    }
    return cachedLanguage;
}

bool LanguagePreference::setLanguage (i18n::Language language)
{
    const juce::ScopedLock lock (stateLock);
    cachedLanguage = language;
    haveRead = true;
    lastRefreshMs = juce::Time::getApproximateMillisecondCounter();
    const auto persisted = ui_preferences::write (file, kLanguageKey, code (language));
    sessionOverride = ! persisted;
    return persisted;
}

void LanguagePreference::refreshNowForTest()
{
    const juce::ScopedLock lock (stateLock);
    if (! sessionOverride)
        refreshUnlocked();
    lastRefreshMs = juce::Time::getApproximateMillisecondCounter();
}

void LanguagePreference::refreshUnlocked()
{
    const auto stored = ui_preferences::read (file, kLanguageKey);
    cachedLanguage = stored == "ja" ? i18n::Language::japanese
                   : stored == "en" ? i18n::Language::english
                                    : systemLanguage;
    haveRead = true;
}
}
