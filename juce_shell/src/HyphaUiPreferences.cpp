#include "HyphaUiPreferences.h"
#include "HyphaPreferenceFileLock.h"
#include "AtomicFile.h"
#include "KirinTestStorage.h"
#include <optional>
#include <utility>
#include <map>

namespace hypha::ui_preferences
{
namespace
{
constexpr auto kHeader = "KIRIN_HYPHA_UI_PREFERENCES_V1";
constexpr int maxPreferenceBytes = 16384;

std::optional<juce::MemoryBlock> readPreferenceBytes (const juce::File& file)
{
    if (! file.existsAsFile()) return std::nullopt;
    auto stream = file.createInputStream();
    if (! stream || ! stream->openedOk()) return std::nullopt;
    const auto size = stream->getTotalLength();
    if (size <= 0 || size > maxPreferenceBytes) return std::nullopt;
    juce::MemoryBlock bytes (static_cast<std::size_t> (size));
    if (stream->read (bytes.getData(), static_cast<int> (size)) != size || ! stream->isExhausted())
        return std::nullopt;
    return bytes;
}

std::optional<juce::StringArray> settingLines (const juce::File& file)
{
    const auto bytes = readPreferenceBytes (file);
    if (! bytes) return std::nullopt;
    juce::StringArray lines;
    lines.addLines (juce::String::createStringFromData (bytes->getData(), static_cast<int> (bytes->getSize())));
    if (lines.isEmpty() || lines[0].trim() != kHeader)
        return std::nullopt;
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
    const auto lines = settingLines (file);
    if (! lines) return {};
    for (const auto& line : *lines)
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
    const auto bytes = readPreferenceBytes (defaultFile());
    return bytes && watchViewEnabledInBytes (*bytes);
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

// Empty, oversized or without our header: nothing can ever be merged into it. A file another
// preference format wrote, and one that merely cannot be read now, are left where they are.
static bool damagedBeyondMerge (const juce::File& file)
{
    if (! file.existsAsFile() || file.isSymbolicLink()) return false;
    auto stream = file.createInputStream();
    if (! stream || ! stream->openedOk()) return false;
    const auto size = stream->getTotalLength();
    char head[64] {};
    const auto want = static_cast<int> (juce::jmin<juce::int64> (size, sizeof (head) - 1));
    if (size < 0 || stream->read (head, want) != want) return false;
    const auto first = juce::String::fromUTF8 (head, want).upToFirstOccurrenceOf ("\n", false, false).trim();
    if (size > maxPreferenceBytes) return true;
    return first != kHeader && ! (first.startsWith ("KIRIN_") && first.contains ("_UI_PREFERENCES_V"));
}

// The old bytes are kept under a new name beside the file; nothing is deleted.
static bool setAside (const juce::File& file)
{
    const auto aside = file.getSiblingFile (file.getFileName() + ".broken-" + juce::Uuid().toString().substring (0, 12));
    return ! aside.exists() && hypha::storage::write_guard::permitMutation (file)
        && hypha::storage::write_guard::permitMutation (aside) && file.moveFileTo (aside);
}

static bool writeBatch (const juce::File& file, const std::map<juce::String,juce::String>& values)
{
    if (file.getParentDirectory().createDirectory().failed())
        return false;

    static juce::CriticalSection mergeLock;
    const juce::ScopedLock guard (mergeLock);
    FileLock processLock (file);
    if (! processLock.acquired()) return false;
    // Failure to read an existing preference is not the same as a new file.
    // Don't replace other settings with defaults when a merge cannot be made.
    // A damaged file would refuse every later change, so it is moved aside first.
    if (damagedBeyondMerge (file) && ! setAside (file)) return false;
    auto decoded = file.exists() ? settingLines (file)
                                 : std::optional<juce::StringArray> (juce::StringArray {});
    if (! decoded) return false;
    auto& lines = *decoded;
    for (const auto& entry : values)
    {
        const auto& key=entry.first; const auto& value=entry.second;
        bool replaced = false;
        for (auto& line : lines)
            if (line.upToFirstOccurrenceOf ("=", false, false).trim() == key)
            {
                line = key + "=" + value;
                replaced = true;
            }
        if (!replaced) lines.add(key + "=" + value);
    }

    const auto text = juce::String (kHeader) + "\n" + lines.joinIntoString ("\n") + "\n";
    return text.getNumBytesAsUTF8() <= static_cast<unsigned> (maxPreferenceBytes)
        && hypha::storage::writeText (file, text, false, false, "\n");
}

bool write (const juce::File& file,const juce::String& key,const juce::String& value)
{ return writeBatch(file,{{key,value}}); }

ui_write::Receipt writeDeferred (const juce::File& file, const juce::String& key, const juce::String& value)
{
    struct Pending
    {
        std::mutex mutex;
        bool scheduled=false;
        std::map<juce::String,std::pair<juce::String,ui_write::Receipt>> values;
    };
    static std::mutex mapMutex;
    static std::map<std::string,std::weak_ptr<Pending>> files;
    auto path=file.getFullPathName().toStdString();
    std::shared_ptr<Pending> pending;
    {
        std::lock_guard<std::mutex> lock(mapMutex);
        pending=files[path].lock();
        if (!pending) { pending=std::make_shared<Pending>(); files[path]=pending; }
    }
    auto receipt=std::make_shared<std::atomic<ui_write::Queue::Result>>(ui_write::Queue::Result::pending);
    std::lock_guard<std::mutex> lock(pending->mutex);
    if (auto it=pending->values.find(key); it!=pending->values.end())
        it->second.second->store(ui_write::Queue::Result::superseded);
    pending->values[key]={value,receipt};
    if (pending->scheduled) return receipt;
    pending->scheduled=true;
    auto queued=ui_write::Queue::shared().submit(path,"preference-key-batch",true,{},
        [file,pending](const ui_write::Queue::Guard&)
        {
            decltype(pending->values) batch;
            {
                std::lock_guard<std::mutex> lock(pending->mutex);
                batch.swap(pending->values); pending->scheduled=false;
            }
            std::map<juce::String,juce::String> values;
            for (const auto& entry:batch) values.emplace(entry.first,entry.second.first);
            bool ok=false;
            try { ok=writeBatch(file,values); } catch (...) {}
            for (const auto& entry:batch) entry.second.second->store(ok
                ? ui_write::Queue::Result::persisted : ui_write::Queue::Result::failed);
            return ok;
        });
    if (queued->load()==ui_write::Queue::Result::cancelled)
    {
        for (const auto& entry:pending->values) entry.second.second->store(ui_write::Queue::Result::cancelled);
        pending->values.clear(); pending->scheduled=false;
    }
    return receipt;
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
    if (ui_write::Queue::finished(pendingWrite))
    {
        sessionOverride = !ui_write::Queue::persisted(pendingWrite);
        pendingWrite.reset(); lastRefreshMs = now;
    }
    if (! sessionOverride && !pendingWrite && (! haveRead || now - lastRefreshMs >= kRefreshIntervalMs))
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

ui_write::Receipt LanguagePreference::setLanguageDeferred (i18n::Language language)
{
    const juce::ScopedLock lock(stateLock);
    cachedLanguage = language; haveRead = true; sessionOverride = true;
    lastRefreshMs = juce::Time::getApproximateMillisecondCounter();
    pendingWrite = ui_preferences::writeDeferred(file, kLanguageKey, code(language));
    return pendingWrite;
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
