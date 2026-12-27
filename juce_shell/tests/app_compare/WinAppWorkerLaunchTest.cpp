#include "../../src/app_compare/WinAppWorkerLaunch.h"
#include <atomic>
#include <thread>
#include <system_error>
int main() {
    using namespace hypha::app_compare;
    unsigned failures = 0; std::atomic<int> completions {0};
    std::thread worker;
    if(startWinAppWorker([] { throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again)); },
                         [&]() noexcept { ++failures; }) || worker.joinable() || failures != 1 || completions != 0) return 1;
    if(!startWinAppWorker([&] { worker = std::thread([&] { ++completions; }); },
                          [&]() noexcept { ++failures; }) || !worker.joinable()) return 2;
    worker.join();
    return failures != 1 || completions != 1;
}
