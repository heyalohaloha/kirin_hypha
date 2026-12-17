// Windows implementation fragment, included only from the owning .cpp file(s).
#pragma once
// Private fragment of PostAppWinCapture.cpp. No audio, application names or
// executable paths go in the per-user restoration journal.
namespace direct
{
using Records = std::vector<Record>;
inline juce::String encode (const Records& records)
{
    juce::Array<juce::var> list;
    for (const auto& row : records)
    {
        auto* object = new juce::DynamicObject;
        const juce::var item (object);
        object->setProperty ("version", 1);
        object->setProperty ("endpoint", row.key.first);
        object->setProperty ("instance", row.key.second);
        object->setProperty ("root", static_cast<int> (row.root.pid));
        object->setProperty ("rootBirth", juce::String (static_cast<juce::int64> (row.root.birth)));
        object->setProperty ("pid", static_cast<int> (row.leaf.pid));
        object->setProperty ("birth", juce::String (static_cast<juce::int64> (row.leaf.birth)));
        object->setProperty ("mute", row.before.mute != FALSE);
        object->setProperty ("level", static_cast<double> (row.before.level));
        object->setProperty ("applied", static_cast<double> (reduced));
        list.add (item);
    }
    return juce::JSON::toString (juce::var (list), true, 17);
}
inline bool decode (const juce::String& text, Records& records)
{
    const auto json = juce::JSON::parse (text);
    const auto* list = json.getArray();
    if (! list || list->isEmpty() || list->size() > 32) return false;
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
        if (row.key.first.isEmpty() || row.key.second.isEmpty()
            || ! row.leaf.valid() || ! row.root.valid() || row.leaf.pid > INT_MAX || row.root.pid > INT_MAX
            || row.root.birth > row.leaf.birth || ! eligible (true, true, true, false, row.before.level)
            || std::any_of (records.begin(), records.end(), [&] (auto& r) { return r.key == row.key; })) return false;
        records.push_back (row);
    }
    // Reject unexpected fields, non-canonical numbers, a different applied
    // level or a muted baseline. A partial record never authorizes a write.
    return encode (records) == text;
}

struct Journal
{
    juce::File file;
    Handle exclusive;
    juce::String expected;
    bool acquire (bool onlyExisting)
    {
        const auto path = juce::SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {});
        if (path.length() < 3 || path[1] != ':' || path[2] != '\\'
            || GetDriveTypeW (path.substring (0, 3).toWideCharPointer()) != DRIVE_FIXED) return false;
        const auto folder = juce::File (path).getChildFile ("Kirin Hypha");
        file = folder.getChildFile ("app-direct-mute.json");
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
        if (! file.existsAsFile() || file.getSize() <= 0 || file.getSize() > 262144) return false;
        expected = file.loadFileAsString();
        return decode (expected, records);
    }
    bool unchanged() const
    {
        return exclusive.value && (expected.isEmpty() ? ! file.exists()
            : file.existsAsFile() && file.getSize() <= 262144 && file.loadFileAsString() == expected);
    }
    bool write (const Records& records)
    {
        if (! unchanged() || records.size() > 32) return false;
        if (records.empty())
        {
            if (expected.isNotEmpty() && ! file.deleteFile()) return false;
            expected.clear();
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
        const DWORD flags = MOVEFILE_WRITE_THROUGH | (expected.isEmpty() ? 0 : MOVEFILE_REPLACE_EXISTING);
        if (! flushed || ! unchanged()
            || ! MoveFileExW (name.toWideCharPointer(), file.getFullPathName().toWideCharPointer(), flags))
        {
            temp.deleteFile();
            return false;
        }
        expected = text;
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
inline bool definitelyGone (const Process& leaf)
{
    Handle live (OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, leaf.pid));
    if (! live.value && GetLastError() == ERROR_INVALID_PARAMETER) return true;
    if (live.value && WaitForSingleObject (live.value, 0) == WAIT_OBJECT_0) return true;
    const auto created = appBirth (leaf.pid);
    return created && leaf.birth != created;
}
inline bool reconcile (Journal& journal)
{
    Records pending, unresolved;
    if (! journal.load (pending)) return false;
    if (pending.empty()) return true;
    for (const auto& row : pending)
    {
        Targets present;
        if (scan (row.root, present, &row) && present.size() == 1
            && restore (row, present.begin()->second, nullptr)) continue;
        // A confirmed dead or reused PID cannot ever own this old instance.
        // Access failure, disconnection and sharing are NOT proof of death.
        if (definitelyGone (row.leaf)) continue;
        unresolved.push_back (row);
    }
    return journal.write (unresolved) && unresolved.empty();
}
inline void recover()
{
    Journal journal;
    if (journal.acquire (true)) reconcile (journal);
}
}
