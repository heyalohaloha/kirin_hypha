#pragma once
#include "../src/AtomicFile.h"
#include <condition_variable>
#include <cstdio>
#include <future>
#include <mutex>

namespace
{
// Keep the last completed boundary in CTest even when the process aborts.
void receiptStage (int cycle, const char* stage)
{
   #if JUCE_WINDOWS
    const auto pid = ::_getpid();
   #else
    const auto pid = ::getpid();
   #endif
    std::fprintf (stderr, "receipt pid=%ld cycle=%d %s\n", static_cast<long> (pid), cycle, stage);
    std::fflush (stderr);
}

struct PluginReceiptStore
{
    std::mutex mutex;
    std::condition_variable changed;
    bool entered = false, released = false;
    int calls = 0;
    static bool save (void* context, const char* file, const char* text)
    {
        auto& self = *static_cast<PluginReceiptStore*> (context);
        {
            std::unique_lock<std::mutex> lock (self.mutex);
            ++self.calls;
            self.entered = true;
            self.changed.notify_all();
            self.changed.wait (lock, [&] { return self.released; });
        }
        return hypha::storage::writeText (juce::File (file), juce::String::fromUTF8 (text), false, false, "\n");
    }
    bool awaitEntry()
    {
        std::unique_lock<std::mutex> lock (mutex);
        return changed.wait_for (lock, std::chrono::seconds (30), [&] { return entered; });
    }
    void release()
    {
        const std::lock_guard<std::mutex> lock (mutex);
        released = true;
        changed.notify_all();
    }
};

int testReceiptPluginLifetime (const juce::File& plugin, const juce::File& pinModule)
{
    std::cout.flush();
    receiptStage (0, "creating sandbox");
    ValidationStorageSandbox sandbox;
    // This tiny module has no Rust TLV or JUCE static owners that could mask a missing pin.
    receiptStage (0, "loading unpinned control");
    juce::DynamicLibrary control;
    require (control.open (pinModule.getFullPathName()), "load an unpinned control module");
    control.close();
    require (!mapped (pinModule), "the control module really unmaps before any pin");
    receiptStage (0, "control unmapped, reloading and pinning");
    require (control.open (pinModule.getFullPathName()), "reload the control module");
    const auto retain = reinterpret_cast<bool(*)()> (control.getFunction ("retainReceiptProbeModule"));
    require (retain != nullptr && retain() && retain(), "pin the production code once for repeated requests");
    control.close();
    require (mapped (pinModule), "the explicit production pin survives the host's last unload");

    for (int cycle = 0; cycle < 3; ++cycle)
    {
        receiptStage (cycle + 1, "loading POST VST3");
        juce::DynamicLibrary library;
        require (library.open (plugin.getFullPathName()), "load the real POST VST3 binary");
        require (library.getFunction ("GetPluginFactory") != nullptr, "the loaded image is a VST3 plugin");
        using Start = void* (*) (const char*, bool (*) (void*, const char*, const char*), void*);
        const auto start = reinterpret_cast<Start> (library.getFunction ("startReceiptControllerProbe"));
        const auto destroy = reinterpret_cast<bool(*)(void*)> (library.getFunction ("destroyReceiptControllerProbe"));
        const auto finish = reinterpret_cast<bool(*)(void*)> (library.getFunction ("finishReceiptControllerProbe"));
        require (start != nullptr && destroy != nullptr && finish != nullptr, "test-only plugin probe exports");
        using CheckStrings = void (*) (void (*) (const void*, const void*));
        const auto checkStrings = reinterpret_cast<CheckStrings> (library.getFunction ("checkReceiptProbeStrings"));
        require (checkStrings != nullptr, "test-only JUCE string ownership probe");
        receiptStage (cycle + 1, "exports resolved, checking JUCE empty strings");
        checkStrings ([] (const void* pluginEmpty, const void* missing)
        {
            const juce::String hostEmpty;
            const auto* host = hostEmpty.getCharPointer().getAddress();
            require (pluginEmpty != host, "host and POST have separate JUCE empty strings");
            require (missing != host, "POST void var must not dispatch to the host's JUCE empty string");
            require (missing == pluginEmpty, "a missing POST property must use POST's own empty string");
        });
        receiptStage (cycle + 1, "JUCE empty strings verified, creating fixture");
        const auto root = sandbox.directory().getChildFile ("cycle-" + juce::String (cycle));
        require (root.createDirectory().wasOk(), "isolated plugin receipt fixture");
        PluginReceiptStore store;
        auto* instance = start (root.getFullPathName().toRawUTF8(), &PluginReceiptStore::save, &store);
        receiptStage (cycle + 1, "start returned, waiting for store");
        require (instance != nullptr && store.awaitEntry(), "the real controller worker enters the held receipt save");
        receiptStage (cycle + 1, "store held, destroying controller");
        auto unloading = std::async (std::launch::async, [&]
        {
            const bool destroyed = destroy (instance);
            receiptStage (cycle + 1, destroyed ? "destroyed, closing VST3" : "destroy failed, closing VST3");
            library.close();
            receiptStage (cycle + 1, "close returned");
            return destroyed;
        });
        const bool closed = unloading.wait_for (std::chrono::seconds (5)) == std::future_status::ready;
        if (!closed) store.release(); // A waiting-destruction regression must fail without hanging the test.
        require (unloading.get() && closed, "controller destruction and plugin unload return while storage is held");
        require (mapped (plugin), "notification code remains resident after the host closes the plugin");
        receiptStage (cycle + 1, "still mapped, releasing store");
        store.release();
        require (finish (instance), "owned notification inputs complete after actual plugin close");
        receiptStage (cycle + 1, "finish returned, reading receipt");
        const auto receipt = root.getChildFile ("library/library/received/12345678-1234-4234-8234-123456789abc.json");
        const auto json = juce::JSON::parse (receipt);
        require (store.calls == 1 && json["format"] == "kirin_hypha_reference_library_received"
            && json["runtime_instance_id"] == receipt.getFileNameWithoutExtension(),
            "exactly one valid receipt survives deletion and unload, with no pending write");
        receiptStage (cycle + 1, "receipt verified");
    }
    std::cout << "Reference receipt lifetime: explicit loader pin, held store, controller destruction and 3 real VST3 close/reopen cycles PASS" << std::endl;
    return 0;
}
}
