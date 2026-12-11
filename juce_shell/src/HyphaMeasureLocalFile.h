#pragma once
#include "AtomicFile.h"
#include <filesystem>

namespace hypha::measure_file
{
inline std::uint8_t writeNewJson (void* context, const std::uint8_t* bytes, std::size_t length) noexcept
{
    if (context == nullptr || bytes == nullptr || length == 0) return 0;
    try
    {
        const auto& file = *static_cast<const juce::File*> (context);
        if (file == juce::File {} || ! file.hasFileExtension ("json") || file.exists()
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
        if (! storage::write_guard::permitMutation (file)) return 0;
        std::error_code error;
        // Install an already complete sibling under the chosen name, without
        // replacing another file even if it appeared while the dialog was open.
        std::filesystem::create_hard_link (
            std::filesystem::u8path (stage.getFullPathName().toRawUTF8()),
            std::filesystem::u8path (file.getFullPathName().toRawUTF8()), error);
        return error ? 0 : 1;
    }
    catch (...) { return 0; }
}
}
