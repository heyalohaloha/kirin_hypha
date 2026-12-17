#pragma once

namespace hypha::live_compare
{
// W5 adds one fixed stamp to the existing clock snapshot, under the same
// sequence. Keep the original metadata budget and bound the new stamp
// independently; neither expansion can hide growth in the other.
static_assert (sizeof (TimingHeader) - sizeof (W5PdcStampWire) <= 224
               && sizeof (W5PdcStampWire) <= 64 && sizeof (TimingEvidence) <= 72,
               "preparation and the W5 stamp must remain fixed-size metadata, not an audio history");
}
