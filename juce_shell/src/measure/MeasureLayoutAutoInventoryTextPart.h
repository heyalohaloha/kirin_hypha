    static juce::String autoInventoryBlockText (const juce::String& code)
    {
        if (code == unverifiedStoppedCopy) return "No stopped test here. Use SOUND for playback";
        if (code == "BLOCKED PRE POST BUILD MISMATCH") return "Reopen DAW: PRE/POST version mismatch";
        if (code == "BLOCKED PLAYING") return "Stop playback; wait for Start";
        if (code == "BLOCKED AU LOGIC PLAYING") return "Stop playback; use the empty track";
        if (code == "BLOCKED LOGIC ROUTE") return "Use empty instrument track";
        if (code == "BLOCKED LOGIC PRE CHECK NOT QUIET") return "Stop measurement track input";
        if (code == dawProcessingStopped) return "Bring the DAW window to the front";
        if (code == "BLOCKED CUBASE READING PAIR") return "Keep the current PRE and POST";
        if (code == "BLOCKED STUDIO NO RECENT PROCESSING") return "Check enabled PRE and POST";
        if (code == "BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY") return "Use SOUND for playback";
        if (code == "BLOCKED AAX TRANSPORT UNCONFIRMED") return "Try play, then stop";
        if (code == "BLOCKED VST CALLBACK SIZE CHANGING") return "Keep the settings and wait";
        if (code == "BLOCKED AU LOGIC STOPPED CALLBACK") return "Check empty instrument track";
        if (code == "BLOCKED AU HOST IDENTITY") return "Check the AU plug-in";
        if (code == "BLOCKED REAPER FAMILY") return "Check PRE and POST formats";
        if (code == "BLOCKED REAPER DEVICE BUFFER") return "Check Audio > Device";
        if (code == "BLOCKED REAPER NO RECENT PROCESSING")
            return "Keep REAPER in front";
        if (code == "BLOCKED CUBASE NO RECENT PROCESSING")
            return "Turn on track Monitor";
        if (code == "BLOCKED SONAR DEVICE BUFFER")
            return "Open Driver Settings";
        if (code == "BLOCKED STUDIO PRO DEVICE BUFFER")
            return "Check Audio Setup > Audio Device";
        if (code == "BLOCKED HOST") return "Check the PRE/POST pair";
        if (code == "BLOCKED REAPER AU DEVICE SOURCE") return "Check Audio > Device";
        if (code == "BLOCKED BUFFER") return "Check DAW audio settings";
        if (code == "BLOCKED BUFFER SOURCE") return "Check the device buffer";
        if (code == "BLOCKED CUBASE DEVICE BUFFER") return "Check Studio Setup";
        if (code == "BLOCKED CUBASE GEOMETRY ONLY") return "Check Studio Setup";
        if (code == "BLOCKED CUBASE NATIVE CLOCK UNVERIFIED") return "Check PRE and POST timing";
        if (code == "BLOCKED AAX RECORDING OR BYPASS") return "Check recording and bypass";
        if (code == "BLOCKED AAX PLAYBACK ENGINE") return "Open Playback Engine";
        if (code == "BLOCKED AAX MAC OUTPUT BUFFER") return "Open Playback Engine";
        if (code == "BLOCKED AAX NO RECENT PROCESSING") return "Turn off Dynamic Plugin Processing";
        if (code == "BLOCKED OS") return "Check About This Mac";
        if (code == "BLOCKED AU SEPARATE PROCESS") return "Check PRE and POST";
        if (code == "BLOCKED ADMISSION") return "Keep playback stopped";
        if (code == "BLOCKED SONAR NO RECENT PROCESSING") return "Check Audio Engine and FX";
        if (code == "BLOCKED POST") return "Open POST > MEASURE";
        if (code == "BLOCKED MODE") return "Choose AUTO or SIGNAL";
        if (code == "BLOCKED CONTROL") return "Keep playback stopped";
        if (code == "BLOCKED PAIR") return "Select PRE in POST";
        if (code == "BLOCKED STOPPED PAIR") return "Choose PRE again";
        if (code == "BLOCKED OTHER MEASUREMENT") return "Wait for the other measurement to finish";
        if (code == "BLOCKED PRE UNAVAILABLE") return "Check PRE and POST";
        if (code == "BLOCKED PRE NOT RUNNING") return "Turn PRE's bypass off";
        if (code == "BLOCKED NATIVE FORMAT CHANGED") return "Wait for Start";
        if (code == "BLOCKED OFFLINE RENDER") return "Wait for render to end";
        if (code == "BLOCKED OUTPUT") return "Wait for audio to end";
        if (code == "BLOCKED SIGNAL OUTPUT") return "Wait for test output";
        if (code == "BLOCKED MUTES LEFT") return "Restore output via a new POST";
        if (code == "BLOCKED AU RECORDING OR BYPASS") return "Stop recording; check bypass";
        if (code == "BLOCKED AU FORMAT") return "Check rate and channels";
        if (code == "BLOCKED AU LOGIC BUFFER") return "Check Logic audio output";
        if (code == "BLOCKED LOGIC DUPLICATE PRE") return "Use a new PRE instance";
        if (code == "BLOCKED LOGIC DUPLICATE POST") return "Use a new POST instance";
        if (code == "BLOCKED PLAN INCOMPLETE SINE CYCLE") return "Try 1000 Hz for 1 second";
        if (code == "BLOCKED PLAN LEVEL DURATION GRID") return "Try a 0.4-second duration";
        return blockText (code);
    }
