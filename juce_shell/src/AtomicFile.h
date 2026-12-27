#pragma once
#include <juce_core/juce_core.h>
#include "StorageWriteGuard.h"

#if JUCE_WINDOWS
// windows.h と同じ宣言（windows.h は small などの macro を持ち込むので、見出しには入れない）。
extern "C" __declspec (dllimport) int __stdcall MoveFileExW (const wchar_t*, const wchar_t*, unsigned long);
#endif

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

// 期限つきの小さい知らせを、書き終えた stage で 1 回で置き換える。Windows の File::replaceFileIn（ReplaceFileW）は
// 前の file の属性と ACL を写し、置き場の親を何度も開く（実測 8.3 ms、MoveFileExW は 3.0 ms）。知らせには要らないので
// 先に MoveFileExW を試し、読み手が開いている間などで断られた時だけ今までの置き換えに戻る。
inline bool replaceShortLived (const juce::File& stage, const juce::File& target)
{
   #if JUCE_WINDOWS
    if (MoveFileExW (stage.getFullPathName().toWideCharPointer(), target.getFullPathName().toWideCharPointer(), 1ul) != 0) return true;
   #endif
    return stage.replaceFileIn (target);
}

// 数秒で書き直す期限つきの知らせ用。disk への同期（Windows の FlushFileBuffers）をしない。置き換えは replaceShortLived、断られたら writeText と同じ道。
inline bool writeLeaseText (const juce::File& target, const juce::String& text)
{
    if (target == juce::File {} || target.isDirectory()) return false;
    if (!write_guard::permitMutation(target)) return false;
    const auto stage = temporarySibling(target);
    if (!write_guard::permitMutation(stage)) return false;
    juce::TemporaryFile temporary (target, stage);
    {
        // writeText は改行を選ぶと 1 byte ずつ書くので、全部を 1 回で渡す。buffer なし：書けたかがここで分かる。
        const auto bytes = text.removeCharacters ("\r");
        juce::FileOutputStream stream (temporary.getFile(), 0);
        if (! stream.openedOk() || ! stream.write (bytes.toRawUTF8(), bytes.getNumBytesAsUTF8())) return false;
    }
    if (!write_guard::permitMutation(target)) return false;
    return replaceShortLived (temporary.getFile(), target) || temporary.overwriteTargetFileWithTemporary();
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
