#pragma once

#include <juce_core/juce_core.h>
#include <memory>

#include "HyphaLanguage.h"
#include "HyphaUiWriteQueue.h"

// The user-level presentation settings PRE and POST share, one `key=value` line each under a
// header, in one small file (ui-preferences.txt). A write replaces only its own key and goes
// through a temporary file, so hover help and the language never overwrite each other.
namespace hypha::ui_preferences
{
juce::File defaultFile();
inline constexpr auto watchViewKey = "kirin-os-watch-view";
bool sharedWatchViewEnabled();
struct WatchPermissionStamp;
struct WatchPermissionReadLease;
// With a stamp, revalidate the exact pinned snapshot. Without one, pin it. A non-null lease
// keeps normal preference writes ordered after confirmation; release it on this message turn.
std::shared_ptr<WatchPermissionReadLease> holdWatchPermission (std::shared_ptr<const WatchPermissionStamp>&);
// The value stored for `key`, or an empty string when the bounded file is missing/unreadable
// or does not contain the key.
juce::String read (const juce::File&, const juce::String& key);
// Only merge a valid existing preference file, or create a new one.
bool write (const juce::File&, const juce::String& key, const juce::String& value);
ui_write::Receipt writeDeferred (const juce::File&, const juce::String& key, const juce::String& value);
}

namespace hypha
{
// The language Hypha shows when it runs as a plug-in: the one chosen in MENU, or the system's
// display language until a choice is made. The file is read only on the message thread, at most
// once a second, so a choice made in POST reaches every open PRE without per-editor I/O.
class LanguagePreference final
{
public:
    LanguagePreference (juce::File storageFile, juce::String systemDisplayLanguage);

    static LanguagePreference& shared();

    i18n::Language language();
    // Stores an explicit choice. When the file cannot be written the choice still holds for this
    // session, and the caller tells the user (R-28).
    bool setLanguage (i18n::Language);
    ui_write::Receipt setLanguageDeferred (i18n::Language);
    void refreshNowForTest();

private:
    void refreshUnlocked();

    juce::File file;
    i18n::Language systemLanguage;
    juce::CriticalSection stateLock;
    i18n::Language cachedLanguage;
    bool haveRead = false;
    bool sessionOverride = false;
    ui_write::Receipt pendingWrite;
    juce::uint32 lastRefreshMs = 0u;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LanguagePreference)
};
}
