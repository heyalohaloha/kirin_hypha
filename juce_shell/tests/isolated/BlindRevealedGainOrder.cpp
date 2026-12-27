#include "../../src/HyphaBlindRevealedGainOrder.h"
using namespace hypha::blind_preference;
static_assert (inRevealedButtonOrder (true, -5., -1.).first == -5.);
static_assert (inRevealedButtonOrder (false, -5., -1.).first == -1.);
static_assert (inRevealedButtonOrder (false, -5., -1.).second == -5.);
static_assert (!showRevealedGains(false, false) && showRevealedGains(true, false)
              && showRevealedGains(false, true) && showRevealedGains(true, true));
int main() {}
