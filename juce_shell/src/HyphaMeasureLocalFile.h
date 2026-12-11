#pragma once
#include "AtomicFile.h"
namespace hypha::measure_file
{
bool installWithoutReplace (const juce::File& stage, const juce::File& target);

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
        // The closed sibling must hold the whole document before exposing a final name.
        if (! stage.existsAsFile() || stage.isSymbolicLink()
            || static_cast<std::uint64_t> (stage.getSize()) != static_cast<std::uint64_t> (length)
            || ! storage::write_guard::permitMutation (file)) return 0;
        return installWithoutReplace (stage, file) ? 1 : 0;
    }
    catch (...) { return 0; }
}
}
