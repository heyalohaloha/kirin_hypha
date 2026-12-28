#pragma once
#include "AtomicFile.h"
#include "MeasureResultReadback.h"
#include "kirin_hypha_measure_display_ffi.h"
#include <juce_cryptography/juce_cryptography.h>
#include <optional>
namespace hypha::measure_file
{
inline constexpr auto resultExtension = ".hyphameasure";
// The saved result's kind and time identify it without exposing track, project or source names.
inline juce::File defaultMeasureDestination (const juce::File& dir, const juce::String& timestamp, std::uint8_t mode)
{
    if (! dir.isDirectory() || mode > 2u) return {};
    const auto name = juce::String ("Hypha-MEASURE-") + (mode == 0u ? "AUTO" : mode == 1u ? "SOUND" : "SIGNAL") + "-" + timestamp;
    for (int i = 0; i < 1000; ++i)
    {
        const auto suffix = i == 0 ? juce::String {} : "-" + juce::String (i);
        const auto path = dir.getChildFile (name + suffix + resultExtension);
        const auto table = path.withFileExtension ("csv");
        if (! path.exists() && ! path.isSymbolicLink()
            && (mode != 0u || (! table.exists() && ! table.isSymbolicLink()))) return path;
    }
    return {};
}

inline juce::File withResultExtension (const juce::File& file)
{
    if (file != juce::File {} && file.getFileExtension().isEmpty())
        return file.withFileExtension (resultExtension);
    return file;
}

inline const char* writeNotice (std::uint8_t result, bool automatic) noexcept
{
    if (result == KIRIN_MEASURE_FILE_STALE) return "Not saved: the display changed. Save again.";
    if (result == KIRIN_MEASURE_FILE_WRITTEN) return automatic ? "AUTO saved as JSON and CSV" : "Measurement result saved locally";
    if (result == KIRIN_MEASURE_FILE_JSON_ONLY && automatic) return "JSON saved. CSV could not be saved.";
    return automatic ? "Neither file was saved. Choose another writable folder with free space."
                     : "The result was not saved. Choose another writable folder with free space.";
}
// A name that is already in use is kept; the editor says so where it shows a finished save.
inline bool isNameTaken (const char* issue)
{
    const juce::String text (issue);
    return text.startsWith ("The result or its CSV already exists") || text.startsWith ("A file with that name already exists")
        || text.startsWith ("That name is already in use");
}
inline constexpr auto soundSaveStale = "SOUND result changed. Nothing was saved. To save the current 400 ms, press Save result again.";
inline const char* soundSaveFailure (std::uint8_t result, bool extensionOk, bool alreadyExists) noexcept
{
    if (result == KIRIN_MEASURE_FILE_STALE) return soundSaveStale;
    if (! extensionOk) return "Use the .hyphameasure extension. The SOUND result was not saved.";
    if (alreadyExists) return "That name is already in use. Choose another name for the SOUND result.";
    return "The SOUND result was not saved. Choose another writable folder with free space.";
}
// A duplicate, wrong extension or absent parent needs no write attempt. It
// does not certify permissions: the guarded writer still decides on the real path.
inline const char* explicitSoundDestinationIssue (const juce::File& candidate)
{
    if (candidate == juce::File {}) return nullptr; // chooser cancel is handled by the ticket owner
    if (! candidate.hasFileExtension (resultExtension))
        return soundSaveFailure (KIRIN_MEASURE_FILE_IO_FAILED, false, false);
    if (candidate.exists() || candidate.isSymbolicLink())
        return soundSaveFailure (KIRIN_MEASURE_FILE_IO_FAILED, true, true);
    if (! candidate.getParentDirectory().isDirectory())
        return "The save folder is not available. Choose a different folder. Nothing was saved.";
    return nullptr;
}
// Only definite file-name/folder facts. A synchronized, external or
// sandboxed location still needs the real protected no-replace transaction.
inline const char* explicitResultDestinationIssue (const juce::File& candidate, bool automatic)
{
    if (candidate == juce::File {}) return nullptr;
    if (! candidate.hasFileExtension (resultExtension))
        return "Use the .hyphameasure extension. Nothing was saved.";
    if (! candidate.getParentDirectory().isDirectory())
        return "The save folder is not available. Choose a different folder. Nothing was saved.";
    const auto occupied = [] (const juce::File& f) { return f.exists() || f.isSymbolicLink(); };
    if (automatic && (occupied (candidate) || occupied (candidate.withFileExtension ("csv"))))
        return "The result or its CSV already exists. Choose a different name for both. Nothing was saved.";
    if (! automatic && occupied (candidate))
        return "A file with that name already exists. Choose a different name. Nothing was saved.";
    return nullptr;
}
bool installWithoutReplace (const juce::File& stage, const juce::File& target);
#if ! JUCE_WINDOWS
// The path for volumes without an exclusive rename or hard links (exFAT).
bool installByExclusiveCopy (const juce::File& stage, const juce::File& target);
#endif

struct WriteReceipt
{
    std::optional<juce::SHA256> jsonDigest;
    bool publicationUncertain {};
};
struct WriteDestination
{
    const juce::File& file;
    WriteReceipt* receipt;
};

inline std::uint8_t writeResultAndReceipt (void* context, const std::uint8_t* bytes,
                                           std::size_t length) noexcept
{
    if (! context) return 0;
    auto& destination = *static_cast<WriteDestination*> (context);
    if (destination.receipt)
    {
        destination.receipt->jsonDigest.reset();
        destination.receipt->publicationUncertain = false;
    }
    if (! bytes || length == 0 || length > maximumResultBytes) return 0;
    try
    {
        const auto& file = destination.file;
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
            || static_cast<std::uint64_t> (stage.getSize()) != static_cast<std::uint64_t> (length)) return 0;
        {
            // Close the read handle before the no-replace installation, including on Windows.
            juce::FileInputStream stream (stage);
            if (! stream.openedOk()
                || ! exactStagedBytes (bytes, length, [&] (void* data, int n) { return stream.read (data, n); })
                || stream.getStatus().failed()) return 0;
        }
        if (! storage::write_guard::permitMutation (file)) return 0;
        // Bind the receipt to the exact checked bytes, not a later path lookup.
        const auto digest = destination.receipt ? std::optional<juce::SHA256> (juce::SHA256 (bytes, length))
                                                : std::nullopt;
        if (! installWithoutReplace (stage, file)) return 0;
        if (destination.receipt) destination.receipt->jsonDigest = digest;
        return 1;
    }
    catch (...)
    {
        if (destination.receipt) destination.receipt->publicationUncertain = true;
        return 0;
    }
}

// Tests and simple sinks retain the no-receipt entry without reinterpreting
// a juce::File as a receipt context.
inline std::uint8_t writeNewMeasureResult (const juce::File* file, const std::uint8_t* bytes,
                                           std::size_t size) noexcept
{
    if (! file) return 0;
    WriteDestination destination { *file, nullptr };
    return writeResultAndReceipt (&destination, bytes, size);
}

// Both siblings must be fully staged before either final name appears.
// Install without replacement, even after the chooser's last check. If a
// concurrent creator wins the second name, report failure; never unlink
// an already visible path that may now belong to somebody else.
inline std::uint8_t writeAutoAndReceipt (void* context, const std::uint8_t* json, std::size_t n,
                                  const std::uint8_t* csv, std::size_t m) noexcept
{
    if (! context) return 0;
    auto& destination = *static_cast<WriteDestination*> (context);
    if (destination.receipt)
    {
        destination.receipt->jsonDigest.reset();
        destination.receipt->publicationUncertain = false;
    }
    if (! json || ! csv || ! n || ! m || n > maximumResultBytes || m > maximumResultBytes) return 0;
    bool jsonPublished = false;
    try
    {
        const auto& file = destination.file;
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
            if (! tmp.existsAsFile() || tmp.isSymbolicLink() || static_cast<std::uint64_t> (tmp.getSize()) != length)
                return false;
            juce::FileInputStream read (tmp);
            return read.openedOk()
                && exactStagedBytes (bytes, length, [&] (void* out, int n) { return read.read (out, n); })
                && read.getStatus().wasOk();
        };
        if (! stage (a, json, n) || ! stage (b, csv, m) || ! vacant (file) || ! vacant (table))
            return 0;
        const auto digest = destination.receipt ? std::optional<juce::SHA256> (juce::SHA256 (json, n))
                                                : std::nullopt;
        if (! installWithoutReplace (a, file)) return 0;
        jsonPublished = true;
        if (destination.receipt) destination.receipt->jsonDigest = digest;
        if (vacant (table) && installWithoutReplace (b, table)) return KIRIN_MEASURE_FILE_WRITTEN;
    }
    catch (...)
    {
        if (destination.receipt) destination.receipt->publicationUncertain = true;
    }
    return jsonPublished ? KIRIN_MEASURE_FILE_JSON_ONLY : 0;
}
inline std::uint8_t writeNewAuto (const juce::File* file, const std::uint8_t* json, std::size_t n,
                                  const std::uint8_t* csv, std::size_t m) noexcept
{
    if (! file) return 0;
    WriteDestination destination { *file, nullptr };
    return writeAutoAndReceipt (&destination, json, n, csv, m);
}
}
