#pragma once
#include "AtomicFile.h"
#include "kirin_hypha_measure_display_ffi.h"
namespace hypha::measure_file
{
inline constexpr auto resultExtension = ".hyphameasure";

inline juce::File withResultExtension (const juce::File& file)
{
    if (file != juce::File {} && file.getFileExtension().isEmpty())
        return file.withFileExtension (resultExtension);
    return file;
}

inline const char* writeNotice (std::uint8_t result, bool automatic) noexcept
{
    if (result == KIRIN_MEASURE_FILE_STALE) return "The displayed measurement is no longer available to save";
    if (result == KIRIN_MEASURE_FILE_WRITTEN) return automatic ? "AUTO saved as JSON and CSV" : "Measurement result saved locally";
    if (result == KIRIN_MEASURE_FILE_JSON_ONLY && automatic) return "JSON saved. CSV could not be saved.";
    return automatic ? "Check both files and choose a new name for JSON and CSV"
                     : "The result could not be saved. Choose a new .hyphameasure file";
}
bool installWithoutReplace (const juce::File& stage, const juce::File& target);

inline std::uint8_t writeNewMeasureResult (void* context, const std::uint8_t* bytes, std::size_t length) noexcept
{
    if (context == nullptr || bytes == nullptr || length == 0) return 0;
    try
    {
        const auto& file = *static_cast<const juce::File*> (context);
        if (file == juce::File {} || ! file.hasFileExtension (resultExtension) || file.exists()
            || file.isSymbolicLink() || !file.getParentDirectory().isDirectory()
            || ! storage::write_guard::permitMutation (file))
            return 0;
        const auto stage = storage::temporarySibling (file);
        if (! storage::write_guard::permitMutation (stage)) return 0;
        juce::TemporaryFile temporary (file, stage);
        {
            juce::FileOutputStream stream (temporary.getFile());
            if (! stream.openedOk() || ! stream.write (bytes, length)) return 0;
            stream.flush();
            if (stream.getStatus().failed()) return 0;
        }
        // The closed sibling must hold the whole document before exposing a final name.
        if (! stage.existsAsFile() || stage.isSymbolicLink()
            || static_cast<std::uint64_t> (stage.getSize()) != static_cast<std::uint64_t> (length)
            || ! storage::write_guard::permitMutation (file)) return 0;
        return installWithoutReplace (stage, file) ? 1 : 0;
    }
    catch (...) { return 0; }
}

// Both siblings must be fully staged before either final name appears.
// Install without replacement, even after the chooser's last check. If a
// concurrent creator wins the second name, report failure; never unlink
// an already visible path that may now belong to somebody else.
inline std::uint8_t writeNewAuto (void* context, const std::uint8_t* json, std::size_t n,
                                  const std::uint8_t* csv, std::size_t m) noexcept
{
    if (! context || ! json || ! csv || ! n || ! m) return 0;
    bool jsonPublished = false;
    try
    {
        const auto& file = *static_cast<const juce::File*> (context);
        const auto vacant = [] (const juce::File& f) {
            return ! f.exists() && ! f.isSymbolicLink() && storage::write_guard::permitMutation (f);
        };
        if (file == juce::File {} || ! file.hasFileExtension (resultExtension) || ! file.getParentDirectory().isDirectory()) return 0;
        const auto table = file.withFileExtension ("csv");
        if (! vacant (file) || ! vacant (table)) return 0;
        const auto a = storage::temporarySibling (file), b = storage::temporarySibling (table);
        if (a == b || ! vacant (a) || ! vacant (b)) return 0;
        juce::TemporaryFile first (file, a), second (table, b);
        const auto stage = [] (const juce::File& tmp, const std::uint8_t* bytes, std::size_t length) {
            {
                juce::FileOutputStream stream (tmp);
                if (! stream.openedOk() || ! stream.write (bytes, length)) return false;
                stream.flush();
                if (stream.getStatus().failed()) return false;
            }
            return tmp.existsAsFile() && ! tmp.isSymbolicLink() && static_cast<std::uint64_t> (tmp.getSize()) == length;
        };
        if (! stage (a, json, n) || ! stage (b, csv, m) || ! vacant (file) || ! vacant (table)
            || ! installWithoutReplace (a, file)) return 0;
        jsonPublished = true;
        if (vacant (table) && installWithoutReplace (b, table)) return KIRIN_MEASURE_FILE_WRITTEN;
    }
    catch (...) {}
    return jsonPublished ? KIRIN_MEASURE_FILE_JSON_ONLY : 0;
}
}
