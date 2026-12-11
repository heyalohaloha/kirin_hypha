#include "HyphaMeasureLocalFile.h"
#include <filesystem>
#if JUCE_WINDOWS
 #include <windows.h>
#elif JUCE_MAC
 #include <cerrno>
 #include <stdio.h>
#endif

namespace hypha::measure_file
{
bool installWithoutReplace (const juce::File& stage, const juce::File& target)
{
    // A filesystem without hard links can still publish a complete sibling.
    // Never set the replace-existing flag for a user's selected output.
   #if JUCE_WINDOWS
    return MoveFileExW (stage.getFullPathName().toWideCharPointer(),
                        target.getFullPathName().toWideCharPointer(), MOVEFILE_WRITE_THROUGH) != 0;
   #else
    const auto source = stage.getFullPathName();
    const auto destination = target.getFullPathName();
    #if JUCE_MAC && defined (RENAME_EXCL)
    if (::renamex_np (source.toRawUTF8(), destination.toRawUTF8(), RENAME_EXCL) == 0) return true;
    if (errno != ENOTSUP && errno != EINVAL) return false;
    #endif
    std::error_code error;
    std::filesystem::create_hard_link (std::filesystem::u8path (source.toRawUTF8()),
        std::filesystem::u8path (destination.toRawUTF8()), error);
    return !error;
   #endif
}
}
