#pragma once

// Included only by PluginEditorObservatory.cpp.
void KirinHyphaEditor::showNoteDialog()
{
    if (! isPost || noteDialog != nullptr) return;
    noteDialog = hypha::note_dialog::create (*this, textLookAndFeel, logicalPresentationContext());
    const juce::Component::SafePointer<KirinHyphaEditor> safe (this);
    noteDialog->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe] (int result)
        {
            auto* owner = safe.getComponent();
            if (owner == nullptr || owner->noteDialog == nullptr) return;
            const auto memo = owner->noteDialog->getTextEditorContents ("memo").trim();
            if (result == 1)
            {
                if (memo.isEmpty()) owner->showToast ("NOTE is empty");
                else if (owner->processorRef.addNote (memo))
                    owner->showToast ("NOTE added at current sample");
                else owner->showToast ("NOTE could not be added at current sample");
            }
            owner->noteDialog.reset();
        }), false);
}
