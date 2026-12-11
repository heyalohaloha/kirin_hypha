#pragma once
#include "AtomicFile.h"
#include <filesystem>
#if JUCE_WINDOWS
 #include <windows.h>
#elif JUCE_MAC
 #include <cerrno>
 #include <stdio.h>
#endif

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
        // Prefer a same-folder no-replace rename on the released platforms.
        // A filesystem that cannot create hard links (e.g. removable media)
        // should still be able to save without replacing somebody's file.
       #if JUCE_WINDOWS
        return MoveFileExW (stage.getFullPathName().toWideCharPointer(),
                            file.getFullPathName().toWideCharPointer(), MOVEFILE_WRITE_THROUGH) != 0 ? 1 : 0;
       #else
        const auto source = stage.getFullPathName();
        const auto target = file.getFullPathName();
        #if JUCE_MAC && defined (RENAME_EXCL)
        if (::renamex_np (source.toRawUTF8(), target.toRawUTF8(), RENAME_EXCL) == 0) return 1;
        if (errno != ENOTSUP && errno != EINVAL) return 0;
        #endif
        std::error_code error;
        std::filesystem::create_hard_link (
            std::filesystem::u8path (source.toRawUTF8()),
            std::filesystem::u8path (target.toRawUTF8()), error);
        return error ? 0 : 1;
       #endif
    }
    catch (...) { return 0; }
}
}
