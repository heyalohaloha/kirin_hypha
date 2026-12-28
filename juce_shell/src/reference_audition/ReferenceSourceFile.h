#pragma once
#include "ReferenceRuntimeV2Source.h"
#include "ReferenceDeviceIO.h"
#include <atomic>
#include <condition_variable>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <functional>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#if ! JUCE_WINDOWS
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace hypha::reference_audition::revision_detail
{
#if JUCE_WINDOWS
namespace windows_detail {
void* open (const juce::File&); void close (void*) noexcept;
bool revision (void*, RuntimeFileRevision&); bool seek (void*, juce::int64);
int read (void*, void*, int);
}
#endif
inline bool equal (const RuntimeFileRevision& a, const RuntimeFileRevision& b)
{
    return a.deviceId == b.deviceId && a.fileId == b.fileId && a.sizeBytes == b.sizeBytes
        && a.modifiedTimeNs == b.modifiedTimeNs && a.changedTimeNs == b.changedTimeNs;
}
inline bool sameObject (const RuntimeFileRevision& a, const RuntimeFileRevision& b)
{ return a.deviceId == b.deviceId && a.fileId == b.fileId && a.sizeBytes == b.sizeBytes; }
// Admission to fresh verification only; never an object or same-volume equality.
inline bool mayRevalidateDeviceChange (const RuntimeFileRevision& receipt, const RuntimeFileRevision& current)
{
#if JUCE_MAC
    return receipt.deviceId.isNotEmpty() && current.deviceId.isNotEmpty() && receipt.deviceId != current.deviceId
        && receipt.fileId.isNotEmpty() && receipt.fileId == current.fileId
        && receipt.sizeBytes.isNotEmpty() && receipt.sizeBytes == current.sizeBytes
        && receipt.modifiedTimeNs.isNotEmpty() && receipt.modifiedTimeNs == current.modifiedTimeNs
        && receipt.changedTimeNs.isNotEmpty() && receipt.changedTimeNs == current.changedTimeNs;
#else
    juce::ignoreUnused (receipt, current);
    return false;
#endif
}
// A no-follow, five-field observation of the current registered path.
using PathRevision = bool (*) (const juce::File&, RuntimeFileRevision&);
inline juce::String number (std::uint64_t n) { return juce::String (std::to_string (n)); }

#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
class OpenFile;
inline std::atomic<void (*)()> hashReadHook { nullptr }, pageReadHook { nullptr };
inline std::atomic<OpenFile*> watchedPageFile { nullptr };
inline std::atomic<int> verifyFailureForTest { 0 };
// Fails the next open on this thread only. A boundary hook must not lose its failure to the monitor.
inline thread_local bool threadOpenFailureForTest = false;
inline std::atomic<bool> persistentReadFailureForTest { false };
inline std::atomic<bool> pathFailureForTest { false }, persistentPathFailureForTest { false };
inline std::atomic<std::uint64_t> pathChecksForTest { 0 }, sourceHashBytesForTest { 0 }, originalReadBytesForTest { 0 };
inline std::mutex originalReadMutexForTest;
inline juce::String originalReadPathForTest;
inline void observeOriginalReadsForTest (const juce::String& path)
{
    const std::lock_guard<std::mutex> lock (originalReadMutexForTest);
    originalReadPathForTest = path; originalReadBytesForTest.store (0);
}
inline std::atomic<const RuntimeSource*> unchangedMetadataForTest { nullptr };
inline bool unchangedRevisionForTest (const juce::String& path, RuntimeFileRevision& revision)
{
    const auto* source = unchangedMetadataForTest.load();
    if (!source || path != source->absolutePath) return false;
    revision = source->revision; return true;
}
#endif

// The hash stream and both revision observations use this same OS handle.
class OpenFile final : public juce::InputStream
{
public:
    explicit OpenFile (const juce::File& file)
    {
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        pathForTest = file.getFullPathName();
        int expected = 1;
        if (std::exchange (threadOpenFailureForTest, false) || verifyFailureForTest.compare_exchange_strong (expected, 0)) return;
        // The refusal is about the registered file. Hypha's own copy in the temporary folder stays readable.
        const auto only = sourceOpenErrorFileForTest.load();
        if (const int told = sourceOpenErrorForTest.load(); told != 0 && ! pathForTest.contains ("kirin-hypha-reference-cache")
            && (only == 0 || only == pathForTest.hashCode64()))
        { openError = told; return; }
#endif
#if JUCE_WINDOWS
        handle = windows_detail::open (file);
#else
       #if JUCE_MAC
        deviceIO = DeviceIO::forPath (file);
        if (!deviceIO)
       #endif
        // Regular audio files are unchanged. An input that vanished or is no
        // longer a regular file must not tie up the Reference reader at open.
        if ((handle = ::open (file.getFullPathName().toRawUTF8(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK)) < 0)
            openError = errno;
#endif
        RuntimeFileRevision r;
        if (revision (r)) length = r.sizeBytes.getLargeIntValue();
    }
    ~OpenFile() override
    {
#if JUCE_WINDOWS
        windows_detail::close (handle);
#else
        if (handle >= 0) ::close (handle);
#endif
    }
    juce::String failureName() const { return readFailureName (openError); }
    bool revision (RuntimeFileRevision& r) const
    {
#if JUCE_WINDOWS
        if (! windows_detail::revision (handle, r)) return false;
#else
        struct stat i {};
       #if JUCE_MAC
        if (deviceIO) { if (!deviceIO->stat (false, i)) return false; }
        else
       #endif
        if (handle < 0 || ::fstat (handle, &i) != 0) return false;
        if (!S_ISREG (i.st_mode) || i.st_size < 0) return false;
        r.deviceId = number (std::uint64_t (i.st_dev)); r.fileId = number (std::uint64_t (i.st_ino));
        r.sizeBytes = number (std::uint64_t (i.st_size));
#if JUCE_MAC
        const auto mt = i.st_mtimespec, ct = i.st_ctimespec;
#else
        const auto mt = i.st_mtim, ct = i.st_ctim;
#endif
        r.modifiedTimeNs = number (std::uint64_t (mt.tv_sec) * 1000000000 + std::uint64_t (mt.tv_nsec));
        r.changedTimeNs = number (std::uint64_t (ct.tv_sec) * 1000000000 + std::uint64_t (ct.tv_nsec));
#endif
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        unchangedRevisionForTest (pathForTest, r);
#endif
        return true;
    }
    juce::int64 getTotalLength() override { return length; }
    juce::int64 getPosition() override { return position; }
    bool isExhausted() override { return failed || position >= length; }
    bool setPosition (juce::int64 p) override
    {
#if JUCE_WINDOWS
        if (!windows_detail::seek (handle, p)) return false;
#else
       #if JUCE_MAC
        if (deviceIO) { if (p < 0) return false; }
        else
       #endif
        if (handle < 0 || ::lseek (handle, p, SEEK_SET) < 0) return false;
#endif
        position = p; return true;
    }
    int read (void* data, int n) override
    {
        if (n <= 0) return 0;
        if (length < 0) { failed = true; return 0; }
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        int expected = 2;
        if (hashingForTest && hashReadStarted && (persistentReadFailureForTest.load()
            || verifyFailureForTest.compare_exchange_strong (expected, 0)))
        { failed = true; return 0; }
#endif
#if JUCE_WINDOWS
        const auto result = windows_detail::read (handle, data, n);
        if (result < 0) { failed = true; return 0; }
#else
        const auto got =
           #if JUCE_MAC
            deviceIO ? deviceIO->read (data, n, position) :
           #endif
            handle < 0 ? -1 : ::read (handle, data, size_t (n));
        if (got < 0) { failed = true; return 0; } const auto result = int (got);
#endif
        if (n > 0 && result == 0 && position < length) failed = true;
        position += result;
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        if (result > 0)
        {
            { const std::lock_guard<std::mutex> lock (originalReadMutexForTest);
              if (pathForTest == originalReadPathForTest) originalReadBytesForTest.fetch_add (static_cast<std::uint64_t> (result)); }
            if (hashingForTest) { sourceHashBytesForTest.fetch_add (static_cast<std::uint64_t> (result)); hashReadStarted = true; if (auto hook = hashReadHook.exchange (nullptr)) hook(); }
            else if (watchedPageFile.load() == this)
                if (auto hook = pageReadHook.exchange (nullptr)) hook();
        }
#endif
        return result;
    }
    bool complete() const { return !failed && position == length; }
    bool readFailed() const { return failed; }
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    void enableHashHook() noexcept { hashingForTest = true; }
#endif
private:
    int openError = 0; // errno of the open that failed; 0 on Windows, whose failures need no other name
#if JUCE_WINDOWS
    void* handle = nullptr;
#else
   #if JUCE_MAC
    DeviceIO* deviceIO = nullptr;
   #endif
    int handle = -1;
#endif
    juce::int64 length = -1, position = 0;
    bool failed = false;
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    juce::String pathForTest;
    bool hashingForTest = false, hashReadStarted = false;
#endif
};

class BorrowedInput final : public juce::InputStream
{
public:
    explicit BorrowedInput (OpenFile& fileIn) : file (fileIn) {}
    juce::int64 getTotalLength() override { return file.getTotalLength(); }
    bool isExhausted() override { return file.isExhausted(); }
    int read (void* data, int size) override { return file.read (data, size); }
    juce::int64 getPosition() override { return file.getPosition(); }
    bool setPosition (juce::int64 position) override { return file.setPosition (position); }
private:
    OpenFile& file;
};

class SharedInput final : public juce::InputStream
{
public:
    explicit SharedInput (std::shared_ptr<juce::InputStream> fileIn, std::shared_ptr<void> ownerIn = {})
        : owner (std::move (ownerIn)), file (std::move (fileIn)) {}
    juce::int64 getTotalLength() override { return file->getTotalLength(); }
    bool isExhausted() override { return file->isExhausted(); }
    int read (void* data, int size) override { return file->read (data, size); }
    std::shared_ptr<juce::InputStream> sharedStream() const { return file; }
    std::shared_ptr<void> lifetime() const { return owner; }
    juce::int64 getPosition() override { return file->getPosition(); }
    bool setPosition (juce::int64 position) override { return file->setPosition (position); }
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    OpenFile* fileForTest() const noexcept { return dynamic_cast<OpenFile*> (file.get()); }
#endif
private:
    std::shared_ptr<void> owner;
    std::shared_ptr<juce::InputStream> file;
};

}
