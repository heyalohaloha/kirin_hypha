#pragma once
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>

#include <map>
#include <memory>
#include <mutex>
#include <typeindex>
#include <utility>

// Pictures, typefaces and text layouts that every window shares. On Windows each of them holds the
// host process's Direct2D objects, so none may be a function-local static or a thread_local: those are
// destroyed while the DLL is being detached, after the graphics threads are gone, and the host then
// crashes as it quits (Pro Tools, 2026-12-23). They live here instead, and JUCE deletes this store on
// the message thread when the last plug-in instance goes. A host that quits without deleting its
// instances runs no destructor at all. scripts/hypha_exit_lifetime.test.mjs keeps it so.
namespace hypha::kept_art
{
enum class Item
{
    understory, mycelium, myceliumSizes, vuChassis, metricChassis,
    ivoryBrush, ivoryGrain, ivoryPaper, ivoryPlate, ivoryCompactPlate, ivoryField, ivoryDials,
    autoTerrain,
    embeddedTypeface, installedTypeface,
    japaneseLines, wrappedHeights, stopReasonRows, balancedReasons
};

class Store final : private juce::DeletedAtShutdown
{
public:
    // Made once by `make`, then shared. The caller's pointer keeps the object alive while it is used.
    template <typename T, typename Make>
    static std::shared_ptr<T> get (Item item, Make&& make)
    {
        // Recursive: one kept object may be made from another (the resized mycelium).
        const std::lock_guard<std::recursive_mutex> hold (mutex);
        if (instance == nullptr)
            instance = new Store();
        if (const auto found = instance->objects.find (item); found != instance->objects.end())
        {
            jassert (found->second.type == std::type_index (typeid (T)));
            return std::static_pointer_cast<T> (found->second.object);
        }
        auto made = std::make_shared<T> (std::forward<Make> (make)());
        instance->objects.emplace (item, Object { std::type_index (typeid (T)), made });
        return made;
    }

    static size_t size()
    {
        const std::lock_guard<std::recursive_mutex> hold (mutex);
        return instance != nullptr ? instance->objects.size() : 0u;
    }

private:
    struct Object
    {
        std::type_index type;
        std::shared_ptr<void> object;
    };

    Store() = default;
    ~Store() override
    {
        const std::lock_guard<std::recursive_mutex> hold (mutex);
        instance = nullptr;
    }

    std::map<Item, Object> objects;
    inline static std::recursive_mutex mutex;
    inline static Store* instance = nullptr;
};

template <typename Make>
juce::Image image (Item item, Make&& make)
{
    return *Store::get<juce::Image> (item, std::forward<Make> (make));
}

inline juce::Image picture (Item item, const void* data, size_t size)
{
    return image (item, [&] { return juce::ImageFileFormat::loadFrom (data, size); });
}

// A small text-layout cache of the message thread. Another thread gets an empty one of its own.
template <typename Memo>
std::shared_ptr<Memo> memo (Item item)
{
    if (! juce::MessageManager::existsAndIsCurrentThread())
        return std::make_shared<Memo>();
    return Store::get<Memo> (item, [] { return Memo {}; });
}
}
