#pragma once
#include <juce_graphics/juce_graphics.h>
#include <functional>
#include <cstdint>
#include <cstring>
#include <utility>
#include "AtomicFile.h"
namespace hypha::capture
{
// Why a chosen PNG was not saved, so the screen can say what to do (2026-11-11).
enum class PngSave { saved, notMade, folderLocked, notWritten, notReplaced, retired };
inline bool replacePngApproved (int button) noexcept { return button == 1; }

// Only the just-encoded capture is supplied, never a user file. Preserve the
// complete image and colour chunks, drop implicit textual/EXIF metadata.
inline bool stripCaptureMetadata (const void* data, size_t size, juce::MemoryBlock& clean)
{
    static constexpr unsigned char signature[] { 137, 80, 78, 71, 13, 10, 26, 10 };
    const auto* bytes = static_cast<const unsigned char*> (data);
    if (bytes == nullptr || size < sizeof (signature) || std::memcmp (bytes, signature, 8) != 0) return false;
    juce::MemoryBlock output;
    output.append (bytes, 8);
    bool sawData = false;
    for (size_t pos = 8; pos < size;)
    {
        if (size - pos < 12) return false;
        const auto* p = bytes + pos;
        const size_t length = (std::uint32_t (p[0]) << 24) | (std::uint32_t (p[1]) << 16)
                            | (std::uint32_t (p[2]) << 8) | p[3];
        if (length > size - pos - 12) return false;
        const auto kind = [p] (const char* expected) { return std::memcmp (p + 4, expected, 4) == 0; };
        if ((pos == 8) != kind ("IHDR") || (pos == 8 && length != 13)) return false;
        if (! kind ("tEXt") && ! kind ("iTXt") && ! kind ("zTXt") && ! kind ("eXIf"))
            output.append (p, length + 12);
        if (kind ("IDAT")) sawData = true;
        pos += length + 12;
        if (kind ("IEND"))
        {
            if (! sawData || length != 0 || pos != size) return false;
            clean = std::move (output);
            return true;
        }
    }
    return false;
}

// Confirm the actual PNG path, not the name before its extension is normalized.
inline void choosePngTarget (const juce::File& chosen,
                             std::function<void (const juce::File&, std::function<void (bool)>)> confirm,
                             std::function<void (const juce::File&)> save)
{
    if (chosen == juce::File {}) return;
    const auto target = chosen.withFileExtension (".png");
    if (! target.exists()) { save (target); return; }
    confirm (target, [target, saveFn = std::move (save)] (bool approved)
    {
        if (approved) saveFn (target);
    });
}

// The chooser has already confirmed replacement. Write a complete sibling first so
// an existing Capture is never appended to, and a failed write leaves it intact.
inline PngSave writePng (const juce::Image& image, const juce::File& target,
                         const std::function<bool()>& stillOwned = {})
{
    if (image.isNull()) return PngSave::notMade;
    if (target == juce::File {}) return PngSave::notWritten;
    if (target.isDirectory()) return PngSave::notReplaced;
    juce::MemoryOutputStream encoded;
    if (! juce::PNGImageFormat().writeImageToStream (image, encoded)
        || encoded.getDataSize() == 0) return PngSave::notMade;
    juce::MemoryBlock clean;
    if (! stripCaptureMetadata (encoded.getData(), encoded.getDataSize(), clean)) return PngSave::notMade;
    if (! target.getParentDirectory().isDirectory()
       #if ! JUCE_WINDOWS
        || ! target.getParentDirectory().hasWriteAccess()
       #endif
       )
        return PngSave::folderLocked;
    juce::TemporaryFile temporary (target, hypha::storage::temporarySibling (target));
    {
        juce::FileOutputStream stream (temporary.getFile(), 0);
        if (! stream.openedOk()) return PngSave::folderLocked;
        if (! stream.write (clean.getData(), clean.getSize())) return PngSave::notWritten;
        stream.flush();
        if (! stream.getStatus().wasOk()) return PngSave::notWritten;
    }
    if (temporary.getFile().getSize() != static_cast<juce::int64> (clean.getSize())) return PngSave::notWritten;
    // The file is already complete and closed. Check immediately before publication;
    // the TemporaryFile removes the sibling on refusal without opening the target.
    if (stillOwned && ! stillOwned()) return PngSave::retired;
    return temporary.getFile().replaceFileIn (target) ? PngSave::saved : PngSave::notReplaced;
}

inline bool saveFrozenPng (const juce::Image& image, const juce::File& target)
{
    return writePng (image, target) == PngSave::saved;
}
}
