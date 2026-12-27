#pragma once
#include "HyphaReferenceComponent.h"

namespace hypha::reference_ui
{
// APP の待ちの面は、今 REFERENCE で出来る事がある人の面を覆わない（進行中の APP は今までどおり全面）。
// 目標が使える人（Kirin OS の利用権）は、library が届く前でも MAKE TARGET と音の file を使える。
inline bool keepsReferenceBesideApp (const State& ref) noexcept
{
    return ref.libraryReceived || ref.osOnline || ref.bSelected || ref.kirinOsRequest
        || ref.audibleComparisonSlot != 0 || ref.switchingSlot != 0 || ref.versionBlindArmed
        || ref.heldAttenuationDb < 0.0 || ref.targetsEnabled;
}
}
