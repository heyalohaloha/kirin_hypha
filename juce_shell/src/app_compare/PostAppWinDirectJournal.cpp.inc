// Windows implementation fragment, included only from the owning .cpp file(s).
#pragma once
// Private fragment of PostAppWinCapture.cpp. No audio, application names or
// executable paths go in the per-user restoration journal.
namespace direct
{
using Records = std::vector<Record>;
// Set by a reconcile or a load, read by the message thread for one line of text.
inline std::atomic<bool> ambiguous { false }, broken { false };
inline Time fileTimeNow() noexcept
{
    FILETIME now {};
    GetSystemTimeAsFileTime (&now);
    return (Time (now.dwHighDateTime) << 32u) | now.dwLowDateTime;
}
inline Time processEnded (Process process) noexcept // 0 when it cannot be known
{
    Handle handle;
    handle.value = OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process.pid);
    FILETIME created {}, exited {}, kernel {}, user {};
    DWORD code {};
    if (! handle.value || ! GetProcessTimes (handle.value, &created, &exited, &kernel, &user)
        || ((Time (created.dwHighDateTime) << 32u) | created.dwLowDateTime) != process.birth
        || ! GetExitCodeProcess (handle.value, &code) || code == STILL_ACTIVE) return 0;
    return (Time (exited.dwHighDateTime) << 32u) | exited.dwLowDateTime;
}
// Version 1 is the form without times and without a check value.
inline juce::String encodeBody (const Records& records, int version)
{
    juce::Array<juce::var> list;
    for (const auto& row : records)
    {
        auto* object = new juce::DynamicObject;
        const juce::var item (object);
        object->setProperty ("version", version);
        object->setProperty ("endpoint", row.key.first);
        object->setProperty ("instance", row.key.second);
        object->setProperty ("root", static_cast<int> (row.root.pid));
        object->setProperty ("rootBirth", juce::String (static_cast<juce::int64> (row.root.birth)));
        object->setProperty ("pid", static_cast<int> (row.leaf.pid));
        object->setProperty ("birth", juce::String (static_cast<juce::int64> (row.leaf.birth)));
        object->setProperty ("mute", row.before.mute != FALSE);
        object->setProperty ("level", static_cast<double> (row.before.level));
        object->setProperty ("applied", static_cast<double> (reduced));
        if (version == 2)
        {
            object->setProperty ("written", juce::String (static_cast<juce::int64> (row.written)));
            object->setProperty ("ended", juce::String (static_cast<juce::int64> (row.ended)));
            object->setProperty ("hold", row.hold);
        }
        list.add (item);
    }
    return hypha::json_text::toString (juce::var (list), true, 17);
}
inline juce::String encode (const Records& records)
{
    return juce::String::fromUTF8 (win_direct::sealed (encodeBody (records, 2).toStdString()).c_str());
}
inline bool decode (const juce::String& text, Records& records)
{
    std::string body;
    bool hasSeal = false;
    if (! win_direct::unseal (text.toStdString(), body, hasSeal)) return false;
    const auto content = juce::String::fromUTF8 (body.c_str());
    const auto json = juce::JSON::parse (content);
    const auto* list = json.getArray();
    if (! list || list->isEmpty() || list->size() > 32) return false;
    const int version = hasSeal ? 2 : 1;
    for (const auto& item : *list)
    {
        const auto* object = item.getDynamicObject();
        if (! object) return false;
        const auto value = [&] (const char* key) { return object->getProperty (key); };
        const auto pid = [&] (const char* key) { return static_cast<std::uint32_t> (static_cast<int> (value (key))); };
        const auto time = [&] (const char* key) { return static_cast<Time> (value (key).toString().getLargeIntValue()); };
        Record row { { value ("endpoint").toString(), value ("instance").toString() },
                     { pid ("root"), time ("rootBirth") }, { pid ("pid"), time ("birth") },
                     { static_cast<float> (static_cast<double> (value ("level"))), FALSE } };
        if (version == 2)
        {
            row.written = time ("written");
            row.ended = time ("ended");
            row.hold = static_cast<bool> (value ("hold"));
        }
        if (row.key.first.isEmpty() || row.key.second.isEmpty()
            || ! row.leaf.valid() || ! row.root.valid() || row.leaf.pid > INT_MAX || row.root.pid > INT_MAX
            || row.root.birth > row.leaf.birth || ! eligible (true, true, true, false, row.before.level)
            || std::any_of (records.begin(), records.end(), [&] (auto& r) { return r.key == row.key; })) return false;
        records.push_back (row);
    }
    // Reject unexpected fields, non-canonical numbers, a different applied
    // level or a muted baseline. A partial record never authorizes a write.
    return encodeBody (records, version) == content;
}
inline Time line (const Record& row) noexcept
{
    return win_direct::laterLine (row.ended, row.written, row.leaf.birth);
}

struct Journal
{
    juce::File file;
    Handle exclusive;
    juce::String expected;
    // Apps that quit, or closed their stream, while lowered. Windows starts them
    // again at `reduced`, so the level they had stays on record until it is back.
    Records owed;
    static juce::File location()
    {
        const auto path = juce::SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {});
        if (path.length() < 3 || path[1] != ':' || path[2] != '\\'
            || GetDriveTypeW (path.substring (0, 3).toWideCharPointer()) != DRIVE_FIXED) return {};
        return juce::File (path).getChildFile ("Kirin Hypha").getChildFile ("app-direct-mute.json");
    }
    bool full {}; // the last write was refused for want of room
    const Record* owedFor (const Key& key, Process leaf) const
    {
        const Record* lowest = nullptr;
        for (const auto& row : owed)
        {
            if (row.key == key && row.leaf.same (leaf)) return &row;
            if (row.key.first == key.first && win_direct::startedLater (leaf, line (row))
                && sameApplication (row.key.second.toStdString(), row.leaf.pid, key.second.toStdString(), leaf.pid)
                && (! lowest || row.before.level < lowest->before.level)) lowest = &row;
        }
        return lowest;
    }
    void owe (Record row)
    {
        if (row.ended == 0) row.ended = processEnded (row.leaf);
        owed.erase (std::remove_if (owed.begin(), owed.end(), [&] (const Record& old) { return old.key == row.key; }), owed.end());
        owed.push_back (std::move (row));
    }
    juce::File previous() const { return file.getSiblingFile ("app-direct-mute.prev.json"); }
    static juce::String readText (const juce::File& source)
    {
        return source.existsAsFile() && source.getSize() > 0 && source.getSize() <= 262144
            ? source.loadFileAsString() : juce::String();
    }
    bool acquire (bool onlyExisting)
    {
        file = location();
        if (file == juce::File()) return false;
        const auto folder = file.getParentDirectory();
        if (onlyExisting && ! file.existsAsFile()) return false;
        if (! folder.createDirectory().wasOk()) return false;
        const auto lock = folder.getChildFile ("app-direct-mute.lock");
        auto handle = CreateFileW (lock.getFullPathName().toWideCharPointer(), GENERIC_WRITE | DELETE,
                                   0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (handle == INVALID_HANDLE_VALUE) return false; // another POST owns its adjustments
        exclusive.value = handle;
        return true;
    }
    bool load (Records& records)
    {
        if (! exclusive.value) return false;
        if (! file.exists()) return true;
        if (! file.existsAsFile()) return false;
        expected = readText (file);
        auto source = file;
        bool usable = decode (expected, records);
        if (! usable)
        {
            records.clear();
            source = previous();
            usable = decode (readText (source), records);
        }
        if (usable)
        {
            // The old form has no time of writing: the file's own time stands for it.
            const auto saved = static_cast<Time> (source.getLastModificationTime().toMilliseconds() + 11644473600000LL) * 10000u;
            for (auto& row : records) if (row.written == 0) row.written = saved;
            return true;
        }
        // Neither can be trusted: raise nothing, say so, and keep the evidence aside.
        records.clear();
        broken.store (true);
        if (! file.moveFileTo (file.getSiblingFile ("app-direct-mute.broken.json"))) return false;
        previous().deleteFile();
        expected.clear();
        return true;
    }
    bool unchanged() const
    {
        return exclusive.value && (expected.isEmpty() ? ! file.exists()
            : file.existsAsFile() && file.getSize() <= 262144 && file.loadFileAsString() == expected);
    }
    bool write (const Records& active)
    {
        full = false;
        if (! unchanged()) return false;
        // One active session covers its exact journal key only; another
        // same-app session may still be lowered after a failed recovery.
        // `owed` changes only once the file does: a failed write forgets nothing.
        auto left = owed;
        left.erase (std::remove_if (left.begin(), left.end(), [&] (const Record& row)
        {
            return std::any_of (active.begin(), active.end(), [&] (const Record& live)
            {
                return live.key == row.key; // the on-disk key is unique
            });
        }), left.end());
        // A record that is not restored is never dropped: nothing new is lowered instead.
        if (! win_direct::recordsFit (active.size(), left.size())) { full = true; return false; }
        auto records = active;
        records.insert (records.end(), left.begin(), left.end());
        if (records.empty())
        {
            previous().deleteFile(); // or it would bring finished records back
            if (expected.isNotEmpty() && ! file.deleteFile()) return false;
            expected.clear();
            owed = std::move (left);
            return true;
        }
        const auto text = encode (records);
        Records checked;
        if (text.getNumBytesAsUTF8() > 262144 || ! decode (text, checked)) return false;
        const auto temp = file.getSiblingFile ("app-direct-" + juce::Uuid().toString() + ".tmp");
        const auto name = temp.getFullPathName();
        const auto bytes = static_cast<DWORD> (text.getNumBytesAsUTF8());
        DWORD written {};
        bool flushed {};
        {
            auto f = CreateFileW (name.toWideCharPointer(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
            if (f == INVALID_HANDLE_VALUE) return false;
            Handle close (f);
            flushed = WriteFile (f, text.toRawUTF8(), bytes, &written, nullptr) && written == bytes
                   && FlushFileBuffers (f);
        }
        // Keep the last complete record under another name before replacing it.
        Records last;
        if (decode (expected, last) && ! file.copyFileTo (previous())) { temp.deleteFile(); return false; }
        const DWORD flags = MOVEFILE_WRITE_THROUGH | (expected.isEmpty() ? 0 : MOVEFILE_REPLACE_EXISTING);
        if (! flushed || ! unchanged()
            || ! MoveFileExW (name.toWideCharPointer(), file.getFullPathName().toWideCharPointer(), flags))
        {
            temp.deleteFile();
            return false;
        }
        expected = text;
        owed = std::move (left);
        return unchanged();
    }
};

inline bool restore (const Record& row, Target& target, Events* events)
{
    Reading current;
    if ((events && events->disconnected.load()) || ! target.matches (row.key, false) || ! target.read (current))
        return false;
    switch (decision (row.leaf, target.leaf, true, true, events && events->external.load(),
                      current.level, row.before.level))
    {
        case Recovery::retain: return false;
        case Recovery::discard: return true; // user value, including zero: do not touch
        case Recovery::restore: break;
    }
    GUID context {};
    if (events) context = events->ours;
    else if (CoCreateGuid (&context) != S_OK) return false;
    // Last possible read before Set. Never write mute, including if the user
    // toggled mute while the level was ours. Core Audio has no atomic CAS.
    if (! target.matches (row.key, false) || ! target.read (current)) return false;
    if (current.level != reduced || (events && events->external.load())) return true;
    if (target.volume->SetMasterVolume (row.before.level, &context) != S_OK) return false;
    return target.read (current) && current.level == row.before.level;
}
// Exact sessions keep their own baseline, even when another old instance
// of the same app had a different baseline.
using ExactTarget = std::pair<Key, Process>;
inline bool sameRecordedApp (const Record& a, const Record& b)
{
    return a.key.first == b.key.first
        && sameApplication (a.key.second.toStdString(), a.leaf.pid, b.key.second.toStdString(), b.leaf.pid);
}
// One record whose own session is gone. A later process of the app is raised only
// when it is the single lowered one; two candidates leave the choice to the user.
enum class Settled { done, keep };
inline Settled settleGone (const Record& row, bool onlyRecordOfApp, const std::vector<ExactTarget>& exact,
                           bool& restored)
{
    Targets present;
    if (! scan (row.root, present, &row, nullptr, true)) return Settled::keep;
    std::vector<Targets::value_type*> lowered;
    bool atRecorded = false, atOther = false, unreadable = false;
    for (auto& item : present)
    {
        auto& target = item.second;
        if (std::any_of (exact.begin(), exact.end(), [&] (const auto& known)
            { return known.first == item.first && known.second.same (target.leaf); })) continue;
        Reading current;
        if (! target.matches (item.first, false) || ! target.read (current) || ! target.leaf.valid()
            || ! current.valid()) { unreadable = true; continue; }
        if (! win_direct::startedLater (target.leaf, line (row))) continue;
        if (win_direct::nearReduced (current.level)) lowered.push_back (&item);
        else if (current.level == row.before.level) atRecorded = true;
        else atOther = true;
    }
    const auto choice = win_direct::freshChoice (lowered.size());
    if (choice == win_direct::Fresh::byHand) { ambiguous.store (true); return Settled::keep; }
    if (choice == win_direct::Fresh::raise)
    {
        auto& item = *lowered.front();
        auto& target = item.second;
        Reading current;
        // As in restore(): the last possible read before Set.
        if (unreadable || ! target.matches (item.first, false) || ! target.read (current)) return Settled::keep;
        if (! win_direct::nearReduced (current.level)) return Settled::keep; // moved by the user
        if (target.volume->SetMasterVolume (row.before.level, nullptr) != S_OK
            || ! target.read (current) || current.level != row.before.level) return Settled::keep;
        restored = true;
        return Settled::done;
    }
    return ! unreadable && win_direct::obsolete (onlyRecordOfApp, row.hold, atRecorded, atOther)
        ? Settled::done : Settled::keep;
}
// Each record is restored or kept on its own. One success removes no other record.
inline void settle (Journal& journal, const Records& pending)
{
    std::vector<ExactTarget> exact;
    for (const auto& row : pending) exact.emplace_back (row.key, row.leaf);
    Records gone, restoredRows;
    for (const auto& row : pending)
    {
        Targets present;
        if (! scan (row.root, present, &row) || present.size() > 1)
        { journal.owe (row); continue; }
        if (present.empty()) { gone.push_back (row); continue; }
        if (restore (row, present.begin()->second, nullptr)) restoredRows.push_back (row);
        else journal.owe (row);
    }
    // The lowest level first: an unclear pairing may only come out quieter.
    std::stable_sort (gone.begin(), gone.end(), [] (const Record& a, const Record& b)
    { return a.before.level < b.before.level; });
    for (const auto& row : gone)
    {
        const bool only = std::count_if (pending.begin(), pending.end(), [&] (const Record& other)
        { return sameRecordedApp (row, other); }) == 1;
        bool restored = false;
        if (settleGone (row, only, exact, restored) == Settled::keep) journal.owe (row);
        else if (restored) restoredRows.push_back (row);
    }
    for (auto& left : journal.owed)
        for (const auto& done : restoredRows)
            if (sameRecordedApp (left, done)) left.hold = true;
}
inline bool reconcile (Journal& journal)
{
    Records pending;
    if (! journal.load (pending)) return false;
    ambiguous.store (false);
    if (pending.empty()) return true;
    journal.owed.clear();
    settle (journal, pending);
    return journal.write ({});
}
inline void recover()
{
    Journal journal;
    if (journal.acquire (true)) reconcile (journal);
}
}
