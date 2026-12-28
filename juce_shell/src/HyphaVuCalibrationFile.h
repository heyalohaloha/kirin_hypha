#pragma once
#include <juce_core/juce_core.h>
#include <memory>
#include "AtomicFile.h"
#include "HyphaUiWriteQueue.h"
namespace hypha::vu_calibration
{
// A complete, checked sibling must exist before the one atomic replacement. The injectable
// stream opener lets disposable fixtures cover partial writes and delayed flush failures.
template <typename OpenStream>
bool writeAtomicText (const juce::File& target, const juce::String& text, OpenStream open)
{
    if (target == juce::File {} || target.isDirectory()) return false;
    const auto bytes = text.getNumBytesAsUTF8();
    if (bytes == 0 || bytes > 256) return false;
    juce::TemporaryFile temporary (target, hypha::storage::temporarySibling (target));
    {
        auto stream = open (temporary.getFile());
        if (! stream || ! stream->openedOk() || ! stream->write (text.toRawUTF8(), bytes)) return false;
        stream->flush();
        if (! stream->getStatus().wasOk()
            || stream->getPosition() != static_cast<juce::int64> (bytes)) return false;
    }
    if (temporary.getFile().getSize() != static_cast<juce::int64> (bytes)
        || temporary.getFile().loadFileAsString() != text) return false;
    return temporary.getFile().replaceFileIn (target);
}

inline bool writeAtomicText (const juce::File& target, const juce::String& text)
{
    return writeAtomicText (target, text, [] (const juce::File& file)
        { return std::make_unique<juce::FileOutputStream> (file, 0); });
}
// UI publication only: source timestamp was encoded by the caller, never by the worker.
// Unbuffered stream avoids a destructor-buffer ambiguity. Short-lived records do not fsync.
inline ui_write::Receipt publishLeaseText (const juce::File& root, const juce::File& target,
                    const juce::String& text, ui_write::Lifetime lifetime,
                    std::weak_ptr<void> ownership = {}, bool requireOwner = false, bool clearing = false)
{
    // A clear is often queued just before its owner lets go. It keeps the lease until it is written,
    // and is durable: not expired, not cancelled by the owner, not replaced by a short-lived value.
    const auto kept = clearing ? ownership.lock() : std::shared_ptr<void> {};
    return ui_write::Queue::shared().submit (target.getFullPathName().toStdString(), {}, clearing,
        std::move(lifetime), [root, target, text, ownership, requireOwner, kept] (const ui_write::Queue::Guard& valid)
    {
        const auto lease = kept != nullptr ? kept : ownership.lock();
        if ((requireOwner && !lease) || !valid()) return false;
        const auto parent = target.getParentDirectory();
        if (root.isSymbolicLink() || parent.isSymbolicLink() || target.isSymbolicLink()
            || parent.createDirectory().failed() || root.isSymbolicLink()
            || parent.isSymbolicLink() || target.isSymbolicLink()) return false;
        if (!valid()) return false;
        const auto bytes = text.getNumBytesAsUTF8();
        if (bytes == 0 || bytes > 256) return false;
        juce::TemporaryFile temporary (target, hypha::storage::temporarySibling(target));
        {
            juce::FileOutputStream stream (temporary.getFile(), 0);
            if (!stream.openedOk() || !stream.write(text.toRawUTF8(), bytes)
                || !stream.getStatus().wasOk()
                || stream.getPosition() != static_cast<juce::int64>(bytes)) return false;
        }
        if (temporary.getFile().getSize() != static_cast<juce::int64>(bytes)
            || temporary.getFile().loadFileAsString() != text || !valid()) return false;
        return hypha::storage::replaceShortLived (temporary.getFile(), target);
    });
}

}
