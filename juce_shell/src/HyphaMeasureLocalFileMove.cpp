#include "HyphaMeasureLocalFile.h"
#include <filesystem>
#if JUCE_WINDOWS
 #include <windows.h>
 #include "HyphaMeasureWindowsPath.h"
#elif JUCE_MAC
 #include <stdio.h>
#endif
#if ! JUCE_WINDOWS
 #include <cerrno>
 #include <fcntl.h>
 #include <sys/stat.h>
 #include <unistd.h>
#endif

namespace hypha::measure_file
{
#if ! JUCE_WINDOWS
// exFAT has neither an exclusive rename nor hard links. The name is still only created,
// never replaced (O_EXCL). The stage stays until the copy is read back equal, and only a
// file this call created is removed when it is not.
bool installByExclusiveCopy (const juce::File& stage, const juce::File& target)
{
    juce::MemoryBlock source;
    if (! stage.loadFileAsData (source) || source.getSize() == 0) return false;
    const auto path = target.getFullPathName();
    const int fd = ::open (path.toRawUTF8(), O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) return false;
    const auto size = source.getSize();
    const auto* bytes = static_cast<const char*> (source.getData());
    std::size_t done = 0;
    while (done < size)
    {
        const auto n = ::write (fd, bytes + done, size - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        done += static_cast<std::size_t> (n);
    }
    bool equal = done == size && ::fsync (fd) == 0;
    struct stat written {};
    equal = equal && ::fstat (fd, &written) == 0 && written.st_size == static_cast<off_t> (size);
    if (equal)
    {
        juce::MemoryBlock copy (size);
        std::size_t read = 0;
        while (read < size)
        {
            const auto n = ::pread (fd, static_cast<char*> (copy.getData()) + read, size - read,
                                    static_cast<off_t> (read));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            read += static_cast<std::size_t> (n);
        }
        equal = read == size && juce::SHA256 (copy) == juce::SHA256 (source);
    }
    if (! equal)
    {
        struct stat mine {}, named {};
        if (::fstat (fd, &mine) == 0 && ::lstat (path.toRawUTF8(), &named) == 0
            && mine.st_dev == named.st_dev && mine.st_ino == named.st_ino)
            ::unlink (path.toRawUTF8());
    }
    ::close (fd);
    return equal;
}
#endif

bool installWithoutReplace (const juce::File& stage, const juce::File& target)
{
   #if defined (KIRIN_MEASURE_FILE_WORKER_TEST)
    extern void observeBeforeInstall (const juce::File&, const juce::File&);
    observeBeforeInstall (stage, target);
   #endif
    // A filesystem without hard links can still publish a complete sibling.
    // Never set the replace-existing flag for a user's selected output.
   #if JUCE_WINDOWS
    const auto from = ordinaryLocalInstallPath (stage.getFullPathName().toWideCharPointer());
    const auto to = ordinaryLocalInstallPath (target.getFullPathName().toWideCharPointer());
    return MoveFileExW (from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH) != 0;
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
    if (! error) return true;
    return error != std::errc::file_exists && installByExclusiveCopy (stage, target);
   #endif
}
}
