#include "../../src/signal/WindowsStoppedBufferProof.h"
#include <iostream>
using namespace hypha::signal_product::windows_stopped;
#define OK(x) do { if (!(x)) return __LINE__; } while(false)
int main()
{
    const Pair p{1,2,3,1,true,true};
    for (const auto host : { Host::studioPro, Host::sonar })
    {
        const auto n = host == Host::studioPro ? 528u : 480u; // old real callback, not device configuration
        constexpr auto now = 1'000'000'000ull;
        Callback block{host,6,9,4,3,now,48000,n,true,true,false,false};
        Readback only{Method::callbackSize,host,6,9,4,3,7,8,1,now-30,48000,n,false};
        OK(inspect(block,only,only,false,p).stage==Stage::needNativeSetting);
        OK(inspect(block,{}, {},true,p).stage==Stage::needNativeSetting);
        only.method=Method::settingsText; only.boundToDawOwnedDriver=true;
        OK(inspect(block,only,only,true,p).stage==Stage::needNativeSetting);
        only.method=Method::operatingSystemDefault;
        OK(inspect(block,only,only,true,p).stage==Stage::needNativeSetting);
        // Simulated independent provider's native receipt, deliberately unlike plugin callback length.
        Readback a{Method::exactOpenedDriver,host,6,9,4,3,7,8,1,now-200,48000,512,true};
        auto b=a; b.observedAtNs+=100;
        OK(inspect(block,a,b,false,p).stage==Stage::needIndependentClock);
        OK(inspect(block,a,b,true,{1,2,3,1,true,false}).stage==Stage::exactPairUnknown);
        OK(inspect(block,a,b,true,{1,1,3,1,true,true}).stage==Stage::exactPairUnknown);
        OK(inspect(block,a,b,true,{1,2,4,1,true,true}).stage==Stage::exactPairUnknown);
        const auto evidence=inspect(block,a,b,true,p);
        OK(evidence.stage==Stage::diagnosticOnly && evidence.reportedConfiguredFrames == 512 && evidence.device==7);
        b.driverRevision++; OK(inspect(block,a,b,true,p).stage==Stage::settingMoved);
        b=a; b.observedAtNs=now+1; OK(inspect(block,a,b,true,p).stage==Stage::settingMoved);
        b=a; b.hostInstance++; OK(inspect(block,a,b,true,p).stage==Stage::settingMoved);
        b=a; b.observedAtNs=now-300000000; OK(inspect(block,a,b,true,p).stage==Stage::settingMoved);
        b=a; b.boundToDawOwnedDriver=false; OK(inspect(block,a,b,true,p).stage==Stage::settingMoved);
        block.currentStopped=false; OK(inspect(block,a,b,true,p).stage==Stage::noStoppedProcessing);
        std::cout << (host==Host::studioPro ? "StudioPro" : "Sonar") << '\t' << n
                  << "\told callback stays diagnostic; hypothetical exact 512 condition admits no emission\n";
    }
}
