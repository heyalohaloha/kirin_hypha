#include "../src/HyphaMeasurePainter.h"
#include "../src/HyphaMeasureLive.h"
#include <limits>
#include "../src/HyphaShortcutBindings.h"
#include "../src/HyphaSurfacePresentation.h"
#include <string_view>

using hypha::observatory::Domain;
using hypha::observatory::Role;
using hypha::measure_face::Mode;
using hypha::surface_presentation::measurementDomains;
using hypha::surface_presentation::measurementLabels;

static_assert (measurementDomains.size() == 5 && measurementLabels.size() == 5);
static_assert (measurementDomains[3] == Domain::space && measurementDomains[4] == Domain::measure);
static_assert (std::string_view { measurementLabels[4] } == "MEASURE");
static_assert (! hypha::observatory::domainCapabilities (Role::pre).allows (Domain::measure));
static_assert (hypha::observatory::domainCapabilities (Role::post).allows (Domain::measure));
static_assert (hypha::measure_face::selectedMode (false, false) == Mode::automatic);
static_assert (hypha::measure_face::selectedMode (true, false) == Mode::sound);
static_assert (hypha::measure_face::selectedMode (false, true) == Mode::signal);

int main()
{
    KirinObservatoryFrame frame {};
    frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
    frame.meter.channels = 2;
    frame.meter.observed_frames = 48000;
    frame.meter.lufs_m = -15;
    KirinMeasureSoundView sound {};
    sound.count = 1;
    sound.points[0] = { 0.1, -20., -16., 4. };
    const auto read = [&] (unsigned state, int pair = KIRIN_PAIR_STATUS_PAIRED, bool isolated = false) {
        return hypha::measure_face::live (&frame, isolated, pair, state, sound);
    };
    constexpr auto ready = KIRIN_MEASURE_SOUND_READY;
    if (read (ready).local || read (ready).paired) return 2;
    frame.signal_state = KIRIN_SIGNAL_STATE_ACTIVE;
    frame.meter.state = KIRIN_METER_SESSION_ACTIVE;
    if (! read (ready).paired || read (ready, KIRIN_PAIR_STATUS_WAITING).paired) return 3;
    const auto solo = read (KIRIN_MEASURE_SOUND_NO_PAIR, KIRIN_PAIR_STATUS_UNPAIRED);
    if (! solo.local || solo.paired || ! *solo.hint) return 4;
    if (read (ready, KIRIN_PAIR_STATUS_PAIRED, true).local) return 5;
    if (read (KIRIN_MEASURE_SOUND_NO_ALIGNED_LOUDNESS).paired) return 6;
    const auto cycle = hypha::measure_face::live (&frame, false, KIRIN_PAIR_STATUS_PAIRED,
        KIRIN_MEASURE_SOUND_NO_ALIGNED_LOUDNESS, sound, true, true, true);
    if (! cycle.local || cycle.paired
        || std::string_view (cycle.hint) != "SOUND needs 0.4 s of matching audio. Try one pass without Cycle") return 12;
    if (! hypha::measure_face::live (&frame, false, KIRIN_PAIR_STATUS_PAIRED,
                                    ready, sound, true, true, true).paired) return 13;
    frame.meter_stalled = 1;
    if (read (ready).paired || read (ready).local) return 7;
    frame.meter_stalled = 0;
    frame.meter.channels = 1;
    if (read (ready).paired || ! read (ready).local) return 8;
    frame.meter.channels = 2;
    sound.count = KIRIN_MEASURE_SOUND_POINTS + 1;
    if (read (ready).paired) return 9;
    frame.meter.lufs_m = std::numeric_limits<double>::quiet_NaN();
    if (read (ready).local) return 10;
    for (int available = 240; available <= 884; ++available)
    {
        const auto actions = hypha::measure_face::signalActionWidth (available);
        const auto modes = hypha::measure_face::modeControlWidth (available);
        if (actions < 96 || actions + modes > available) return 11;
    }
    using namespace hypha::shortcuts;
    for (const auto& binding : table::bindings)
        if (binding.command == Command::showMeasure)
            return binding.key == '5' && ! binding.shift && binding.postOnly ? 0 : 1;
    return 1;
}
