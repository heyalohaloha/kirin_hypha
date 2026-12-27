#pragma once
namespace hypha::app_compare {
template<class Start, class OnFailure>
bool startWinAppWorker(Start&& start, OnFailure&& onFailure) noexcept
{
    try { start(); return true; }
    catch (...) { onFailure(); return false; }
}
}
