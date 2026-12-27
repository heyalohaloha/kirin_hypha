# macOS APP: selected-process capture boundary (not enabled)

Source candidate only. The private tap targets one same-user Core Audio process
identified by PID and birth time. HAL owns system-audio consent; no microphone,
screen capture, authorization bypass, default output/rate setter, muting, files
or network transfer are provided. The standalone helper target and audio capture
usage description must be packaged separately from the plug-in.

The borrowed float32 PCM buffer is valid only during a bounded nonblocking sink
call. Stage 1 still needs the checked session/sequence/frame/clock envelope and
monotonic ticks to nanoseconds. The consumer must discard revoked generations
before reading and before emitting. A serialized owner must service consent and
process lifecycle and stop on unknown or revoked permission, route change, or
format change. Audio received from the tap is not an E-output acknowledgement.
The source is not linked by default. Unmuted capture requires proof that the
direct and monitor E outputs do not play twice before E is enabled.

The static test source covers frame validation at 44.1/48/96 kHz and mono.
Apple's stereo mix can duplicate mono into stereo; the delivered format needs
separate device evidence. Native compile and authorized two-source verification
(including consent, leaks and cleanup) remain required.
