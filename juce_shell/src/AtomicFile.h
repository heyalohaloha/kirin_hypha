#pragma once
#include <juce_core/juce_core.h>
#include "StorageWriteGuard.h"

namespace hypha::storage
{
inline juce::String temporaryName() { return ".h" + juce::Uuid().toString().substring (0, 12); }

// Non-RT only. Keep the staging name independent of a UUID/hash target name. A sibling
// retains JUCE's same-volume replacement and RAII cleanup, including failed publication.
inline juce::File temporarySibling (const juce::File& target)
{
    for (;;)
    {
        const auto file = target.getSiblingFile (temporaryName());
        if (file != target && ! file.exists() && ! file.isSymbolicLink()) return file;
    }
}

template <typename OpenStream>
bool writeTextWithStream (const juce::File& target, const juce::String& text,
                          bool asUnicode, bool writeHeaderBytes,
                          const char* lineFeed, OpenStream open)
{
    if (target == juce::File {} || target.isDirectory()) return false;
    if (!write_guard::permitMutation(target)) return false;
    const auto stage = temporarySibling(target);
    if (!write_guard::permitMutation(stage)) return false;
    juce::TemporaryFile temporary (target, stage);
    {
        auto stream = open (temporary.getFile());
        if (! stream || ! stream->openedOk() || ! stream->writeText (text, asUnicode, writeHeaderBytes, lineFeed))
            return false;
        stream->flush();
        if (stream->getStatus().failed()) return false;
    }
    if (!write_guard::permitMutation(target)) return false;
    return temporary.overwriteTargetFileWithTemporary();
}

inline bool writeText (const juce::File& target, const juce::String& text,
                       bool asUnicode = false, bool writeHeaderBytes = false,
                       const char* lineFeed = "\r\n")
{
    return writeTextWithStream (target, text, asUnicode, writeHeaderBytes, lineFeed,
        [] (const juce::File& file) { return std::make_unique<juce::FileOutputStream> (file); });
}

// Non-RT only. Bytes counterpart of writeText: same write guard, sibling staging and replacement.
inline bool writeData (const juce::File& target, const void* data, std::size_t size)
{
    if (target == juce::File {} || target.isDirectory() || (data == nullptr && size != 0)) return false;
    if (!write_guard::permitMutation(target)) return false;
    const auto stage = temporarySibling(target);
    if (!write_guard::permitMutation(stage)) return false;
    juce::TemporaryFile temporary (target, stage);
    {
        juce::FileOutputStream stream (temporary.getFile());
        if (! stream.openedOk() || (size != 0 && ! stream.write (data, size))) return false;
        stream.flush();
        if (stream.getStatus().failed()) return false;
    }
    if (!write_guard::permitMutation(target)) return false;
    return temporary.overwriteTargetFileWithTemporary();
}
}
