#pragma once
#include "app_compare/AppMatchStatusCopy.h"
#include "app_compare/PostHelperRefControl.h"

namespace hypha::reference_ui
{
// 比較が途中で終わった知らせ（phase unavailable）は、面の全体に理由と次の 1 手を出す。聴き比べを続けない人が
// 普段の REFERENCE に戻れるよう、「閉じる」を 1 つ置く。閉じるのはこの知らせの表示だけで、音・選んだ物・
// 記録には触らない。DAW の通常の音へ戻るのを待っている間は閉じる物を出さない。
class AppEndedNotice final
{
public:
    using Snapshot = app_compare::PostAppSnapshot;
    static bool offers (const Snapshot& view) noexcept
    {
        return view.phase == Snapshot::Phase::unavailable && ! app_compare::showsAppReturnPending (view);
    }
    void close (const Snapshot& view) noexcept
    {
        if (! offers (view)) return;
        closed = true;
        why = view.reason;
    }
    // 閉じた後は、始める前の面と同じ見え方の写しを返す。次の比較が始まるか、別の理由で終われば、また知らせる。
    Snapshot presented (Snapshot view) noexcept
    {
        if (view.phase == Snapshot::Phase::hidden) return view; // 別の面を見ている間は覚えたまま
        if (view.phase != Snapshot::Phase::unavailable || view.reason != why) closed = false;
        if (! closed || ! offers (view)) return view;
        Snapshot plain;
        plain.phase = Snapshot::Phase::idle;
        plain.twoMix = view.twoMix;
        plain.hostLive = view.hostLive;
        plain.dawSignal = view.dawSignal;
        plain.aOutputConfirmed = view.aOutputConfirmed;
        plain.volumeNeedsHand = view.volumeNeedsHand;
        return plain;
    }
private:
    bool closed = false;
    app_compare::PostHelperLifecycle::Reason why = app_compare::PostHelperLifecycle::Reason::none;
};
}
