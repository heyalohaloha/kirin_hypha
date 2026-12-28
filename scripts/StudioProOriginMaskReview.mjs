// Compare v33z11+ stage-4 flags. v32s prior-run rows have no flags, so this does
// not diagnose an old 4096 case, or create an origin to start AUTO or SIGNAL.
export function studioOriginReview(witness) {
  if (!Number.isInteger(witness) || witness < 0 || witness > 1023) return null;
  const both = shift => (witness & (3 << shift)) === (3 << shift);
  const pair = shift => !both(shift) ? 'missing' : (witness & (4<<shift)) ? 'equal' : 'different';
  if ((witness & 16) && !both(2) || (witness & 128) && !both(5)) return null;
  return { latency: both(0) ? 'both' : 'missing-side', origin:pair(2), start:pair(5), auxiliary:both(8)?'both':'missing-side' };
}
