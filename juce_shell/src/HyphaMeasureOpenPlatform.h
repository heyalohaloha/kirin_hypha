#pragma once
#include <functional>

namespace hypha::measure_open
{
// Only the editor's explicit action calls this bridge. The completion may run
// off the message thread; the editor returns it there before drawing.
void launchSavedFile (const char* path, std::function<void (bool)> completion);
}
