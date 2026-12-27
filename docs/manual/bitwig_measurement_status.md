# Bitwig Studio: checking a stopped result

These steps help find why AUTO or SIGNAL cannot start while playback is stopped. They do not establish that Bitwig can start stopped measurement. Whether Start is offered in this version is listed in [Stopped measurement by host](screen_and_keys.md#stopped-measurement-by-host). Open POST → MEASURE, leave playback stopped and note the first reason shown. Check that the intended PRE and POST in the same project are the selected pair.

The Bitwig Studio window, an audio engine and a plug-in host can be separate processes. A displayed engine or host name is not proof that both plug-ins share this trial's clock, frame range or device setting. Do not change the plug-in hosting mode to get past a missing pair. If Start stays unavailable or the device buffer menu is absent, keep that test unconfirmed and use SOUND only for the separate playback check.

A saved file must come from the current pair and result type. Reopen the identical file in Kirin OS to verify values and units. Receiving APP audio, switching and returning to DAW audio are separate checks from selecting the app.
