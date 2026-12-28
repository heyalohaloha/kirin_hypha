#pragma once
// The DAW track name travels from real PRE processors to the POST's real PRE list.
#include "../src/HyphaPairLabels.h"
#include "../src/PluginEditor.h"
#include <functional>
#include <vector>

namespace hypha::tests
{
class PreTrackNameCheck final : private juce::Timer
{
public:
    using Processor = KirinHyphaProcessorBase;
    using Make = std::function<std::unique_ptr<Processor> (Processor::Role)>;
    using List = juce::Array<Processor::PreCandidate>;
    // A picture file asks for only the opened PRE list; it asserts no name, so it also draws a build without them.
    explicit PreTrackNameCheck (const Make& make, const juce::File& pictureFile = {})
        : post (make (Processor::Role::Post)), first (make (Processor::Role::Pre)), second (make (Processor::Role::Pre))
    {
        const auto japanese = juce::String::fromUTF8 (u8"ボーカル");
        const auto bounded = juce::String::repeatedString ("a", 80);
        steps = {
            { "PREs without a track name keep an empty host name", [] {}, hosts ({}, {}) },
            { "two PREs publish the same track name",
              [this] { rename (*first, "Vocal"); rename (*second, "Vocal"); }, hosts ("Vocal", "Vocal") },
            { "equal names stay distinguishable in the list", [] {}, [] (const List& list)
              {
                  const pair_labels::MenuLabelIndex index (list);
                  return list.size() == 2 && index.label (list[0]).startsWith ("Vocal (#1) / ID ")
                      && index.label (list[1]).startsWith ("Vocal (#2) / ID ");
              } },
            { "a changed and an over-long name arrive bounded", [this, japanese]
              { rename (*first, japanese); rename (*second, juce::String::repeatedString ("a", 200)); },
              hosts (japanese, bounded) },
            { "a cleared name leaves no old name", [this] { rename (*first, {}); }, hosts ({}, bounded) },
            { "a removed PRE leaves the list", [this] { gone = first->instanceId(); first->releaseResources(); first.reset(); },
              [this] (const List& list)
              { return list.size() == 1 && list[0].instanceId == second->instanceId() && list[0].instanceId != gone; } },
        };
        if (pictureFile != juce::File())
            steps = { { "the PRE list is drawn", [this, japanese]
                { rename (*first, "Vocal"); rename (*second, japanese); drawFrom = std::chrono::steady_clock::now(); },
                [this, pictureFile] (const List& list) { return list.size() == 2 && draw (pictureFile); } } };
        startTimer (100);
    }
    ~PreTrackNameCheck() override
    {
        stopTimer(); editor.reset();
        for (auto* processor : { &first, &second, &post })
            if (*processor) (*processor)->releaseResources();
    }
    bool passed = false;
private:
    struct Step { const char* what; std::function<void()> act; std::function<bool (const List&)> shown; };
    static void rename (Processor& processor, const juce::String& name)
    {
        juce::AudioProcessor::TrackProperties properties;
        properties.name = name;
        processor.updateTrackProperties (properties);
    }
    static juce::String hostOf (const List& list, const juce::String& id)
    {
        for (const auto& candidate : list)
            if (candidate.instanceId == id) return candidate.hostName;
        return "(absent)";
    }
    std::function<bool (const List&)> hosts (const juce::String& a, const juce::String& b)
    {
        return [this, a, b] (const List& list)
        { return list.size() == 2 && hostOf (list, first->instanceId()) == a && hostOf (list, second->instanceId()) == b; };
    }
    template <class Target> static Target* find (juce::Component& root)
    {
        if (auto* match = dynamic_cast<Target*> (&root)) return match;
        for (auto* child : root.getChildren())
            if (auto* match = find<Target> (*child)) return match;
        return nullptr;
    }
    // The product's own list, opened by its own button and drawn as it is.
    bool draw (const juce::File& file)
    {
        if (std::chrono::steady_clock::now() - drawFrom < std::chrono::seconds (2)) return false;
        const i18n::ScopedLanguage language (i18n::Language::japanese);
        editor.reset (makeAutomaticPairEditor (*post));
        editor->addToDesktop (0);
        editor->setVisible (true);
        auto* button = find<PairDropdownButton> (*editor);
        if (button == nullptr || ! button->onClick) return false;
        button->onClick();
        auto* menu = juce::ModalComponentManager::getInstance()->getModalComponent (0);
        if (menu == nullptr) return false;
        auto stream = file.createOutputStream();
        const bool written = stream && stream->setPosition (0) && stream->truncate().wasOk()
            && juce::PNGImageFormat().writeImageToStream (menu->createComponentSnapshot (menu->getLocalBounds()), *stream);
        juce::PopupMenu::dismissAllActiveMenus();
        return written;
    }
    void timerCallback() override
    {
        for (auto* processor : { &post, &first, &second })
            if (*processor && ! fixtureStorageReady (**processor)) return expire ("storage");
        const auto& step = steps[index];
        if (! acted) { step.act(); acted = true; since = std::chrono::steady_clock::now(); }
        if (! step.shown (post->enumeratePreCandidatesForMenu())) return expire (step.what);
        std::cout << "PASS: " << step.what << std::endl;
        acted = false; since = std::chrono::steady_clock::now();
        if (++index < steps.size()) return;
        passed = true; finish();
    }
    void expire (const char* what)
    {
        if (std::chrono::steady_clock::now() - since < std::chrono::seconds (10)) return;
        std::cout << "FAIL: " << what << std::endl;
        finish();
    }
    void finish() { stopTimer(); juce::MessageManager::getInstance()->stopDispatchLoop(); }

    std::unique_ptr<Processor> post, first, second;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    std::chrono::steady_clock::time_point drawFrom;
    std::vector<Step> steps;
    std::size_t index = 0;
    bool acted = false;
    juce::String gone;
    std::chrono::steady_clock::time_point since = std::chrono::steady_clock::now();
};
}
