#pragma once
#include <juce_core/juce_core.h>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>

namespace hypha::reference_audition
{
// 準備の状態（library/preparation.json）は、Kirin OS が動いている間 2 秒ごとに時刻だけ書き直す。更新時刻で見ると、
// 使っていない全部の役が 2 秒ごとに全部を読み直す。時刻を除いた中身で見る。
inline juce::int64 preparationMark (const juce::File& file)
{
    const auto size = file.getSize();
    if (size <= 0) return size;
    if (size > 64 * 1024) return file.getLastModificationTime().toMilliseconds();
    auto text = file.loadFileAsString();
    for (const auto* name : { "\"updated_at_ms\":", "\"expires_at_ms\":" })
    {
        const auto before = text.upToFirstOccurrenceOf (name, false, false);
        if (before.length() == text.length()) continue;
        text = before + text.substring (before.length() + static_cast<int> (std::strlen (name)))
                            .trimCharactersAtStart (" 0123456789");
    }
    return text.hashCode64();
}

// 使っていない役が、Kirin OS の書き替えに気づくための見張り。同じ置き場は、この module の中の全部の役で 1 つ。
// 準備の状態のほかは中を開かず、決まった名の更新時刻と大きさだけを 1 秒に 1 回まで見る（呼んだ役がその回を見て、ほかの役は同じ値を使う）。
// 中身の名が増減するフォルダは、フォルダの更新時刻で分かる。Audio Thread からは呼ばない。
inline std::uint64_t idleLibraryStamp (const juce::File& root, double nowMs)
{
    struct Entry { double at = -1.0e12; std::uint64_t stamp = 0; };
    static std::mutex mutex;
    static std::map<juce::String, Entry> entries;
    const std::lock_guard<std::mutex> lock (mutex);
    auto& entry = entries[root.getFullPathName()];
    if (nowMs >= entry.at && nowMs - entry.at < 900.0) return entry.stamp;
    entry.at = nowMs;
    std::uint64_t stamp = 1469598103934665603ULL;
    const auto mix = [&stamp] (juce::int64 value)
    { stamp = (stamp ^ static_cast<std::uint64_t> (value)) * 1099511628211ULL; };
    for (const auto* name : { "library/manifest.json", "library/sets.json", "library/version_status.json" })
    {
        const auto file = root.getChildFile (name);
        mix (file.getLastModificationTime().toMilliseconds());
        mix (file.getSize());
       #if ! JUCE_WINDOWS
        // 更新時刻は 1 秒刻みでしか読めない。同じ秒に同じ大きさで置き換わった時も、file の番号で分かる。
        mix (static_cast<juce::int64> (file.getFileIdentifier()));
       #endif
    }
    mix (preparationMark (root.getChildFile ("library/preparation.json")));
    for (const auto* name : { "a_bindings", "library/open", "library/presets", "sources", "measurements",
                              "alignments", "ranges", "profiles", "global_preset_catalogs" })
        mix (root.getChildFile (name).getLastModificationTime().toMilliseconds());
    entry.stamp = stamp;
    return stamp;
}
}
