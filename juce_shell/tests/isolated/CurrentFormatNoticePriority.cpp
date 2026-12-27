#include "../../src/measure/CurrentFormatNoticePriority.h"
#include <cassert>
#include <initializer_list>
int main()
{
    using hypha::measure_face::preferCurrentFormatNotice;
    for (const char* reason : { "BLOCKED NATIVE FORMAT CHANGED", "BLOCKED VST CALLBACK SIZE CHANGING", "BLOCKED AU FORMAT" })
        assert (preferCurrentFormatNotice (reason));
    for (const char* live : {"BLOCKED PLAYING", "BLOCKED AU LOGIC PLAYING"})
    {
        assert (hypha::measure_face::preferObservedPlaybackNotice (live));
        assert (! hypha::measure_face::preferCurrentFormatNotice (live)); // separate from stale format
    }
    for (const char* notLive : {"", "BLOCKED AU TRANSPORT", "BLOCKED AAX TRANSPORT UNCONFIRMED",
                                "BLOCKED PAIR", "READY", "BLOCKED OFFLINE RENDER"})
        assert (! hypha::measure_face::preferObservedPlaybackNotice (notLive));
    for (const char* reason : { "BLOCKED ADMISSION", "BLOCKED PAIR", "BLOCKED OUTPUT", "BLOCKED AAX TRANSPORT UNCONFIRMED",
                                 "BLOCKED BUFFER", "Release", "PRESS BODY", "" })
        assert (! preferCurrentFormatNotice (reason));
}
