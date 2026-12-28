#include "../../src/signal/AdmissionDiagnosticTransition.h"
#include "../../src/signal/AdmissionObservationStages.h"
#include <array>
#include <cassert>
int main() {
    using namespace hypha::signal_product;
    assert (std::string_view (stoppedDiagnosticClock (0)) == "not_observed");
    assert (std::string_view (stoppedDiagnosticClock (1)) == "native_vst3");
    assert (std::string_view (stoppedDiagnosticClock (2)) == "native_au");
    assert (std::string_view (stoppedDiagnosticClock (3)) == "native_aax");
    assert (std::string_view (stoppedDiagnosticClock (4)) == "stopped_relative");
    assert (std::string_view (stoppedDiagnosticClock (255)) == "not_observed");
    assert (stoppedDiagnosticWorker (64,128,0,false) == 0);
    assert (stoppedDiagnosticWorker (64,128,129,true) == 0);
    assert (stoppedDiagnosticWorker (64,128,128,false) == ((64u << 2) | 2u));
    assert (stoppedDiagnosticWorker (64,128,128,true) == ((64u << 2) | 1u));
    assert (stoppedDiagnosticWorker (0,64,64,true) == 1);
    assert (stoppedDiagnosticWorkerLabel (0) == "not_observed");
    assert (stoppedDiagnosticWorkerLabel (2) == "different");
    assert (stoppedDiagnosticWorkerLabel (1) == "same");
    AdmissionDiagnosticRepeat repeat; // 同じ中身は初めの 1 行と回数の 1 行
    assert (repeat.observe ("a", 0).write);
    for (unsigned i = 1; i <= 100; ++i) assert (! repeat.observe ("a", i).write && repeat.observe ("a", i).repeated == 0);
    const auto minute = repeat.observe ("a", 60000);
    assert (! minute.write && minute.repeated == 201);
    assert (! repeat.observe ("a", 60001).write);
    const auto changed = repeat.observe ("b", 60002);
    assert (changed.write && changed.repeated == 1);
    repeat.forget();
    assert (repeat.observe ("b", 60003).write);

    AdmissionDiagnosticTransition clockRows;
    assert (clockRows.needed ({1,5,1,2}, "same"));
    clockRows.delivered ({1,5,1,2}, "same");
    assert (! clockRows.needed ({1,5,1,2}, "same"));
    assert (clockRows.needed ({1,5,2,2}, "different"));

    using namespace hypha::signal_product;
static_assert (std::string_view (selectedPreReceipt ("BLOCKED STUDIO PRO DEVICE BUFFER", false, true))
               == "not_reached_device_buffer");
static_assert (std::string_view (selectedPreReceipt ("BLOCKED CUBASE STOPPED TIMING", false, true))
               == "not_reached_stopped_route");
static_assert (std::string_view (selectedPreReceipt ("CUBASE_GEOMETRY_ONLY", false, true))
               == "not_reached_stopped_route");
static_assert (std::string_view (selectedPreReceipt ("CUBASE_GEOMETRY_ONLY", true, true))
               == "exact_registry_observed");
static_assert (selectedPreReceipt ("ENDPOINT_OBSERVATION", true, false) == nullptr);
static_assert (selectedPreReceipt ("BLOCKED PAIR", false, true) == nullptr);
    AdmissionObservationStages<std::array<unsigned, 6>> seen;
    std::array<unsigned, 6> key { 1, 2, 3, 4, 5, 6 };
    auto check = [&] (const char* reason) { return seen.first (key, true, cubaseAdmissionObservationStage (reason)); };
    static_assert (cubaseBeforeEndpointIdentity ("BLOCKED CUBASE NO RECENT PROCESSING"));
    static_assert (cubaseBeforeEndpointIdentity (cubaseGeometryWaitReason (false)));
    static_assert (! cubaseBeforeEndpointIdentity (cubaseGeometryWaitReason (true)));
    static_assert (! cubaseBeforeEndpointIdentity ("BLOCKED SONAR NO RECENT PROCESSING"));
    assert (check ("BLOCKED CUBASE NO RECENT PROCESSING"));
    assert (check (cubaseGeometryWaitReason (false)));
    assert (check (cubaseGeometryWaitReason (true)));
    assert (! check (cubaseGeometryWaitReason (false)));
    assert (! check ("BLOCKED CUBASE NO RECENT PROCESSING"));
    assert (!check ("BLOCKED CUBASE STOPPED TIMING"));
    assert (check ("BLOCKED CUBASE READING PAIR"));
    assert (check ("BLOCKED IDENTITY"));
    assert (check ("BLOCKED CUBASE OBSERVATION CHANGED"));
    assert (check ("CUBASE_GEOMETRY_ONLY"));
    assert (!check ("BLOCKED CUBASE GEOMETRY ONLY"));
    assert (!check ("BLOCKED CUBASE STOPPED TIMING"));
    assert (check ("other"));
    assert (!check ("different generic"));
    assert (!seen.first (key, false));
    assert (check ("BLOCKED CUBASE STOPPED TIMING"));
    ++key[1];
    assert (check ("BLOCKED CUBASE STOPPED TIMING"));
}
