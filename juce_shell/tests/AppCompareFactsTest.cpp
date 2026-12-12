#include "../src/app_compare/PostHelperProductFacts.h"

using hypha::app_compare::nativeFormat;

static_assert(nativeFormat(44100.0).rateHz == 44100);
static_assert(nativeFormat(48000.0).rateHz == 48000);
static_assert(nativeFormat(48000.0).clockDomain == 1);
static_assert(nativeFormat(48000.0).formatGeneration == 480);
static_assert(nativeFormat(96000.0).rateHz == 96000);
static_assert(nativeFormat(88200.0).rateHz == 0);
static_assert(nativeFormat(88200.0).clockDomain == 0);
static_assert(nativeFormat(88200.0).formatGeneration == 0);
static_assert(nativeFormat(47999.9).rateHz == 0);

int main() { return 0; }
