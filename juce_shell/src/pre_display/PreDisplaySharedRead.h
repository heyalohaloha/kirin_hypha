#pragma once
// PRE 表示の受け渡しは、組ごとの thread が同じ file を読む。読みは module で 1 つの覚えを分け合う。
// 無い file は入れ物の folder の更新時刻が替わらない間は開かない。ある file は（更新時刻・大きさ）が替わった時だけ
// 中を読む。Kirin OS は別の名で書いて置き換えるので、現れた・消えた・替わったは folder の更新時刻に出る。
#include <juce_core/juce_core.h>
#include <cstdint>
#include <map>
#include <mutex>

namespace hypha::pre_display
{
// この thread の読みが、前の答えをそのまま使ってよい長さ（ms）。0 は分け合わず直に読む（試験と 1 回だけの読み）。
inline thread_local std::uint32_t sharedReadWindowMs = 0;

template <typename Read>
bool sharedRead (const juce::File& file, juce::MemoryBlock& bytes, Read&& direct)
{
    const auto window = sharedReadWindowMs;
    if (window == 0) return direct (file, bytes);
    struct Folder { std::uint32_t at = 0; juce::int64 modified = 0; bool known = false; };
    struct Seen { std::uint32_t at = 0; juce::int64 folder = 0, modified = 0, size = 0; bool present = false; juce::MemoryBlock bytes; };
    static std::mutex mutex;
    static std::map<juce::String, Folder> folders;
    static std::map<juce::String, Seen> files;
    constexpr std::uint32_t recheckMs = 2000;  // 無い file も直に確かめる間隔
    constexpr juce::int64 settleMs = 200;      // これより新しい更新時刻は信じない
    const std::lock_guard<std::mutex> lock (mutex);
    if (files.size() > 4096 || folders.size() > 4096) { files.clear(); folders.clear(); }
    const auto now = juce::Time::getMillisecondCounter();
    const auto parent = file.getParentDirectory();
    auto& folder = folders[parent.getFullPathName()];
    if (! folder.known || now - folder.at >= window)
        folder = { now, parent.getLastModificationTime().toMilliseconds(), true };
    const bool settled = folder.modified != 0 && juce::Time::currentTimeMillis() - folder.modified >= settleMs;
    const auto key = file.getFullPathName();
    const auto found = files.find (key);
    if (found != files.end() && found->second.folder == folder.modified && settled)
    {
        auto& seen = found->second;
        if (! seen.present && now - seen.at < recheckMs) return false;
        if (seen.present && now - seen.at < window) { bytes = seen.bytes; return true; }
        if (seen.present && seen.modified == file.getLastModificationTime().toMilliseconds() && seen.size == file.getSize())
        { seen.at = now; bytes = seen.bytes; return true; }
    }
    Seen next;
    next.at = now; next.folder = folder.modified;
    next.present = direct (file, next.bytes);
    if (next.present)
    {
        next.modified = file.getLastModificationTime().toMilliseconds();
        next.size = static_cast<juce::int64> (next.bytes.getSize());
        bytes = next.bytes;
    }
    // 在るのに読めなかった 1 回（書き替えとの重なり・検査の app）は「無い」と覚えず、次の見回りで読み直す。
    else if (file.exists()) { files.erase (key); return false; }
    const bool present = next.present;
    files[key] = std::move (next);
    return present;
}
}
