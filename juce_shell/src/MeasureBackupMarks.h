#pragma once
#include "AtomicFile.h"
#include "KirinTestStorage.h"
#include <juce_cryptography/juce_cryptography.h>

// The local backup store, and the mark that says a backup's result already reached a file
// the user chose. A marked backup is not offered again; nothing is removed by marking.
namespace hypha::measure_backup
{
inline juce::File storeRoot()
{
    if (const auto test = storage::testPluginDataRoot())
        return test->getChildFile ("Measure Backups");
    auto root = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    root = root.getChildFile ("Application Support");
   #endif
    return root.getChildFile ("Kirin Hypha").getChildFile ("Measure Backups");
}

inline juce::String proofText (const void* json, std::size_t n, const void* csv, std::size_t m)
{
    return "Kirin Hypha AUTO recovery 1\n" + juce::SHA256 (json, n).toHexString() + "\n"
        + juce::SHA256 (csv, m).toHexString() + "\n";
}

inline juce::File savedMark (const juce::File& backup) { return backup.withFileExtension ("saved"); }

// Called after both files of an AUTO result were written where the user chose. Every backup
// holding exactly these bytes is marked. A failure leaves the backup unmarked, so it is offered again.
inline void markSaved (const void* json, std::size_t n, const void* csv, std::size_t m) noexcept
{
    try
    {
        const auto root = storeRoot();
        if (! json || ! csv || ! n || ! m || root.isSymbolicLink() || ! root.isDirectory()) return;
        const auto proof = proofText (json, n, csv, m);
        for (const auto& marker : root.findChildFiles (juce::File::findFiles, false, "auto-*.ready"))
        {
            const auto mark = savedMark (marker);
            if (! marker.isSymbolicLink() && marker.getSize() == 158 && ! mark.exists() && ! mark.isSymbolicLink()
                && marker.loadFileAsString() == proof)
                storage::writeText (mark, "saved\n", false, false, "\n");
        }
    }
    catch (...) {}
}
}
