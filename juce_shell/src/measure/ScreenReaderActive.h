#pragma once

namespace hypha::measure_face::current_item
{
// Message thread only. Included by the one editor source that hands it to the view.
// The platform calls are in ScreenReaderActive.cpp.
bool screenReaderActive() noexcept;
}
