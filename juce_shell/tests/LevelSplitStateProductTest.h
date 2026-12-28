#pragma once
#include "../src/PluginProcessor.h"
#include "../src/HyphaLevelSplitHandle.h"

// LEVEL の配分は project に保存する。値の無い前の版の project・数でない値・範囲外は初めの形。
template <typename Require>
void verifyLevelSplitState (juce::AudioProcessor::WrapperType wrapper, Require require)
{
    using Processor = KirinHyphaProcessorBase;
    namespace split = hypha::level_split;
    const auto xmlOf = [] (Processor& processor)
    {
        juce::MemoryBlock block;
        processor.getStateInformation (block);
        return juce::AudioProcessor::getXmlFromBinary (block.getData(), static_cast<int> (block.getSize()));
    };
    const auto load = [] (Processor& processor, const juce::XmlElement& xml)
    {
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (xml, block);
        processor.setStateInformation (block.getData(), static_cast<int> (block.getSize()));
    };
    for (auto role : { Processor::Role::Pre, Processor::Role::Post })
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (wrapper);
        Processor original (role);
        original.setLevelSplitPreference (split::presets[3]);
        const auto saved = xmlOf (original);
        require (saved && saved->getIntAttribute (split::preferenceKey, -1) == split::presets[3], "the project holds the LEVEL layout");
        juce::AudioProcessor::setTypeOfNextNewPlugin (wrapper);
        Processor restored (role);
        load (restored, *saved);
        const auto again = xmlOf (restored);
        require (restored.levelSplitPreference() == split::presets[3]
                     && again && again->getIntAttribute (split::preferenceKey, -1) == split::presets[3],
                 "save, load, save keeps the LEVEL layout");

        // 途中の位置をプロジェクトに保存し、その後に選んだ形が新規挿入だけに使われることを確かめる。
        split::Handle handle;
        handle.setArea (0, 400, true);
        handle.setPosition (original.levelSplitPreference());
        int calls = 0;
        handle.onChosen = [&] (int p) { ++calls; original.setLevelSplitPreference (p); };
        const auto pull = [&] (int line, bool interrupt) {
            const int before = original.levelSplitPreference();
            const int origin = split::dragLine (before, 400, true);
            handle.setBounds (0, origin - 12, 300, 24);
            const auto stamp = juce::Time (calls + 1);
            const auto event = [&] (int y) {
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(),
                    { 10.0f, float (12 + y - origin) }, juce::ModifierKeys::leftButtonModifier,
                    1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &handle, &handle, stamp,
                    { 10.0f, 12.0f }, stamp, 1, y != origin);
            };
            handle.mouseDown (event (origin));
            handle.mouseDrag (event (line));
            const int preview = handle.position();
            handle.setPosition (original.levelSplitPreference());
            require (preview != before && handle.position() == preview && original.levelSplitPreference() == before,
                     "polling the processor does not save or replace a preview");
            if (interrupt) handle.finishDrag();
            handle.mouseUp (event (line));
            require (original.levelSplitPreference() == preview && split::rememberedPosition() == preview,
                     "the processor and new inserts retain the last choice");
            return preview;
        };
        const int middle = pull (194, false);
        require (calls == 1 && middle > 0 && middle < split::standardPosition, "one intermediate choice");
        const auto project = xmlOf (original);
        require (project && project->getIntAttribute (split::preferenceKey, -1) == middle, "project holds drag result");
        const int latest = pull (170, true);
        require (calls == 2 && latest == split::standardPosition, "a late release does not save twice");
        load (restored, *project);
        const auto reopened = xmlOf (restored);
        require (restored.levelSplitPreference() == middle && reopened
                     && reopened->getIntAttribute (split::preferenceKey, -1) == middle,
                 "an earlier project keeps its own intermediate choice");
        for (const auto* bad : { static_cast<const char*> (nullptr), "abc", "-5", "4000" })
        {
            auto old = xmlOf (original);
            require (old != nullptr, "state fixture");
            if (bad == nullptr) old->removeAttribute (split::preferenceKey);
            else old->setAttribute (split::preferenceKey, bad);
            load (restored, *old);
            require (restored.levelSplitPreference() == split::defaultPosition, "an old or invalid project opens with Larger graph");
        }
        // 実際の editor の取っ手：引いている間に DAW が復元したら、離しても復元の値が残る。
        {
            juce::AudioProcessor::setTypeOfNextNewPlugin (wrapper);
            Processor live (role);
            live.setLevelSplitPreference (split::defaultPosition);
            std::unique_ptr<juce::AudioProcessorEditor> editor (live.createEditorIfNeeded());
            const std::function<split::Handle* (juce::Component&)> find = [&] (juce::Component& parent) -> split::Handle* {
                for (auto* child : parent.getChildren())
                {
                    if (auto* found = dynamic_cast<split::Handle*> (child)) return found;
                    if (auto* found = find (*child)) return found;
                }
                return nullptr;
            };
            auto* grip = editor != nullptr ? find (*editor) : nullptr;
            require (grip != nullptr, "the editor has the LEVEL divider");
            // editor の大きさや描画に寄らず、ずっと上へ引けば「図を最大に」になる。
            grip->setArea (0, 400, true);
            const auto event = [&] (int y) {
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(),
                    { 10.0f, float (12 + y) }, juce::ModifierKeys::leftButtonModifier,
                    1.0f, 0.0f, 0.0f, 0.0f, 0.0f, grip, grip, juce::Time (1),
                    { 10.0f, 12.0f }, juce::Time (1), 1, y != 0);
            };
            grip->mouseDown (event (0));
            grip->mouseDrag (event (-2000));
            require (grip->position() == split::graphLargestPosition, "the editor divider is being dragged");
            load (live, *project);
            grip->mouseUp (event (-2000));
            require (live.levelSplitPreference() == middle && grip->position() == middle,
                     "a project restored during a drag is not overwritten by the old drag");
        }
        split::rememberPosition (latest);
        juce::AudioProcessor::setTypeOfNextNewPlugin (wrapper);
        Processor inserted (role);
        require (inserted.levelSplitPreference() == split::rememberedPosition() && inserted.levelSplitPreference() == latest,
                 "a new insert uses the last chosen layout");
    }
}
