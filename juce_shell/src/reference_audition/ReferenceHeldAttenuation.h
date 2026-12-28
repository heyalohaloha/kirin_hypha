#pragma once
#include "../AudibleRate.h"
#include "../BeforeAudioWrite.h"
#include "ReferenceDeepestAttenuation.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace hypha::reference_audition
{
// 上限超えの承認の結果。断ったときは理由を言う（R-28：押した利用者に「下げた」と思わせない）。stale：申し出の後に、その役の
// 音・選択・MATCH の失敗が替わった（別の役・古い申し出は承認しない）。
enum class LowerAApproval { lowered, postInUse, refused, stale };

// 承認の申し出。どの役の、どの音・選択の、どの MATCH の失敗に対するものか。失敗の番号は失敗を作った・消したときだけ
// 変わり、同じ音の公開し直しでは変わらない。
struct WaitedPress
{
    juce::String playbackIdentity; // empty: the chosen song was not ready yet
    juce::String choice;           // which song was chosen
    std::uint64_t selection = 0, refusals = 0; // the role's choice, and what the comparison had met by then
    bool refused = false;          // answered at once: nothing waits
};

struct LowerAOffer
{
    int slot = 0;
    double db = 0.0;  // ボタンに出した量（0 未満）。下げるのはこの量（そのときに要る量と同じことは求めない）
    juce::String playbackIdentity;
    std::uint64_t selectionGeneration = 0, failureSerial = 0;
    bool valid() const noexcept { return slot >= 1 && slot <= 3 && db < 0.0 && db >= deepestAttenuationDb && playbackIdentity.isNotEmpty(); }
};

// 2026-10-03（R-12）：B・C・V の MATCH が上限（True Peak）を超えるとき、利用者が承認すれば
// A（POST の出力全体）を差だけ下げて合わせる。参照は元の音量のまま（上げない）。承認した量は試聴の後も、
// 利用者が RETURN で戻すまで保ち、急に上げない（live PRE/POST 比較の POST の減衰と同じ）。オフライン書き出し・
// bypass には掛けない。測定と Record は下げる前の A で取る（Reference の段は測定の後にある）。
// Audio Thread は atomic を読んで直線の ramp で掛けるだけ（確保・ロック・I/O なし）。
class HeldAttenuation
{
public:
    static constexpr double lowerSeconds = 0.05;  // 下げるとき（承認・bypass の後に掛け直すとき）
    static constexpr double raiseSeconds = 0.5;   // 上げるとき（RETURN）

    // メッセージスレッド。承認：今より深いときだけ深くする（浅くするのは RETURN だけ）。待っている RETURN は取り消す。
    void hold (double attenuationDb) noexcept
    {
        if (! std::isfinite (attenuationDb) || attenuationDb >= 0.0) return;
        const auto wanted = static_cast<float> (std::pow (10.0, std::max (deepestAttenuationDb, attenuationDb) / 20.0));
        updateControl ([wanted] (std::uint64_t old) { return pack (std::min (wanted, levelOf (old)), false); });
    }
    void release() noexcept { control.store (pack (1.0f, false), std::memory_order_release); }
    // メッセージスレッド。RETURN：鳴っている役が出力を返してから上げる（役の gain は下げた A に合わせてあり、先に上げると
    // 役が自分の音量より大きく鳴る）。上げ始めは Audio Thread が、役の出力が無いブロックで決める（apply）。
    void requestReturn() noexcept
    {
        updateControl ([] (std::uint64_t old) { return pack (levelOf (old), true); });
    }
    // メッセージスレッド。鳴らせなかった承認を取り消すときだけ、承認の前の量に戻す（下げたままにしない）。役の最初の
    // ブロックがいま作られている途中かもしれないので、RETURN と同じく Audio Thread が、役の出力が無いブロックで上げ始める。
    // その時に `confirmations`（役が聴こえたブロックの数）が `heard` から替わっていたら、もう聴こえた承認なので下げたまま保つ。
    // 利用者の RETURN が待っていれば、そちらが新しいので触らない。
    void restore (double attenuationDb, const std::atomic<std::uint64_t>* confirmations, std::uint64_t heard) noexcept
    {
        const auto wanted = std::isfinite (attenuationDb) && attenuationDb < 0.0
            ? static_cast<float> (std::pow (10.0, std::max (deepestAttenuationDb, attenuationDb) / 20.0)) : 1.0f;
        if (returningIn (control.load (std::memory_order_acquire))) return; // only this thread asks for a return
        undoHeard.store (heard, std::memory_order_release);
        undoConfirmations.store (confirmations, std::memory_order_release); // null: it had not begun, nothing can have sounded
        updateControl ([wanted] (std::uint64_t old) {
            return returningIn (old) || levelOf (old) >= wanted ? old : packUndo (levelOf (old), wanted); });
    }
    // メッセージスレッド。取り消しをやめて下げたまま保った時に 1 度だけ true（役へ渡した下げ幅を元の値へそろえる）。
    bool takeKept() noexcept { return undoKept.exchange (false, std::memory_order_acq_rel); }
    // 利用者が見る下げ幅（RETURN を押したら 0）。
    double targetDb() const noexcept
    {
        const auto current = control.load (std::memory_order_acquire);
        return toDb (finalOf (current));
    }
    bool held() const noexcept
    {
        const auto current = control.load (std::memory_order_acquire);
        return finalOf (current) < 1.0f;
    }
    // RETURN の後、通常の音量へ戻り終わるまで（役が出力を返すのを待つあいだと、0.5 秒の上げ）。
    bool returning() const noexcept
    {
        const auto current = control.load (std::memory_order_acquire);
        return returningIn (current) || (levelOf (current) >= 1.0f && actual.load (std::memory_order_acquire) < 1.0f);
    }
    // 掛けている量が目標に着いた（下げ終わる前・RETURN の待ちのあいだに新しい役を鳴らさない。鳴らすと一瞬大きく聴こえる）。
    bool settled() const noexcept
    {
        const auto current = control.load (std::memory_order_acquire);
        return !returningIn (current)
            && std::abs (actual.load (std::memory_order_acquire) - levelOf (current)) < 1.0e-5f;
    }

    void prepare (double sampleRate) noexcept
    {
        const auto rate = knownRate.update (sampleRate);
        lowerStep.store (static_cast<float> (1.0 / (lowerSeconds * rate)), std::memory_order_release);
        raiseStep.store (static_cast<float> (1.0 / (raiseSeconds * rate)), std::memory_order_release);
    }

    // Audio Thread。usable でない（オフライン書き出し・bypass）ブロックには掛けない。戻ったら下げ直す（ramp）。
    // rolesSilent：このブロックの始めに、出力を持つ役（B・C・V・Blind）が無い。待っている RETURN はそこで上げ始める
    // （その間に承認で深くしていたら、上げない）。
    bool apply (juce::AudioBuffer<float>& buffer, bool usable, bool rolesSilent, BeforeAudioWrite before = {}) noexcept
    {
        auto current = control.load (std::memory_order_acquire);
        if (rolesSilent && returningIn (current))
            // One bounded attempt: a changed approval or return belongs to
            // the newer request and cannot be cleared by this callback.
        {
            const bool keep = undoIn (current) && heardSinceUndo();
            if (control.compare_exchange_strong (current, pack (keep ? levelOf (current) : finalOf (current), false),
                                                 std::memory_order_acq_rel) && keep)
                undoKept.store (true, std::memory_order_release);
        }
        const auto wanted = levelOf (control.load (std::memory_order_acquire));
        if (! usable) { rtLevel = 1.0f; actual.store (1.0f, std::memory_order_release); return false; }
        if (rtLevel == 1.0f && wanted == 1.0f) { actual.store (1.0f, std::memory_order_release); return false; }
        before();
        const auto down = lowerStep.load (std::memory_order_acquire), up = raiseStep.load (std::memory_order_acquire);
        const int frames = buffer.getNumSamples(), channels = buffer.getNumChannels();
        for (int frame = 0; frame < frames; ++frame)
        {
            rtLevel = rtLevel > wanted ? std::max (wanted, rtLevel - down) : std::min (wanted, rtLevel + up);
            for (int channel = 0; channel < channels; ++channel)
                buffer.getWritePointer (channel)[frame] = hypha::finiteAudibleSample (buffer.getWritePointer (channel)[frame] * rtLevel);
        }
        actual.store (rtLevel, std::memory_order_release);
        return frames > 0 && channels > 0;
    }

private:
    static double toDb (float linear) noexcept { return linear >= 1.0f ? 0.0 : 20.0 * std::log10 (std::max (1.0e-6f, linear)); }

    static_assert (std::atomic<std::uint64_t>::is_always_lock_free && sizeof (float) == sizeof (std::uint32_t));
    // One word: the level (32 bits), a return that waits, whether that return undoes an approval, and the level an undo
    // goes back to. A float in (0, 1] needs 30 bits, so the undo keeps its level exactly.
    static constexpr auto returnBit = std::uint64_t { 1 } << 32, undoBit = std::uint64_t { 1 } << 33;
    static constexpr int undoLevelShift = 34;
    static bool undoIn (std::uint64_t state) noexcept { return (state & undoBit) != 0; }
    static std::uint64_t packUndo (float level, float back) noexcept
    { return pack (level, true) | undoBit | ((pack (back, false) & ((std::uint64_t { 1 } << 30) - 1)) << undoLevelShift); }
    // Where the held level ends once a waiting return has been carried out.
    static float finalOf (std::uint64_t state) noexcept
    { return undoIn (state) ? levelOf (state >> undoLevelShift) : returningIn (state) ? 1.0f : levelOf (state); }
    bool heardSinceUndo() const noexcept
    {
        const auto* confirmations = undoConfirmations.load (std::memory_order_acquire);
        return confirmations != nullptr
            && confirmations->load (std::memory_order_acquire) != undoHeard.load (std::memory_order_acquire);
    }
    static bool returningIn (std::uint64_t state) noexcept { return (state & returnBit) != 0; }
    static std::uint64_t pack (float level, bool returning) noexcept
    {
        std::uint32_t bits = 0;
        std::memcpy (&bits, &level, sizeof (bits));
        return bits | (returning ? returnBit : 0);
    }
    static float levelOf (std::uint64_t state) noexcept
    {
        const auto bits = static_cast<std::uint32_t> (state);
        float level;
        std::memcpy (&level, &bits, sizeof (level));
        return level;
    }
    // Message thread only. The audio callback never retries a control update.
    template <typename Update>
    void updateControl (Update update) noexcept
    {
        auto current = control.load (std::memory_order_acquire);
        while (!control.compare_exchange_weak (current, update (current), std::memory_order_acq_rel)) {}
    }
    std::atomic<std::uint64_t> control { pack (1.0f, false) };
    std::atomic<float> actual { 1.0f };
    std::atomic<const std::atomic<std::uint64_t>*> undoConfirmations { nullptr };  // a role of the same controller
    std::atomic<std::uint64_t> undoHeard { 0 };
    std::atomic<bool> undoKept { false };
    std::atomic<float> lowerStep { 1.0f / 2'400.0f }, raiseStep { 1.0f / 24'000.0f };
    hypha::AudibleRate knownRate; // configuration owner only
    float rtLevel = 1.0f;  // Audio Thread のみ
};
}
