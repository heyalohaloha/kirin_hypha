#pragma once

#include "HyphaDialog.h"

#include <functional>
#include <memory>

// The NOTE window for a Record: a memo field, ADD (Return) and CANCEL (Escape), at the size
// its contents need in the language shown (2026-10-18: it was forced to 360x170 after JUCE had laid
// it out, which cut ADD and CANCEL in half at the bottom).
namespace hypha::note_dialog
{
std::unique_ptr<juce::AlertWindow> create (juce::Component& owner, const presentation::Context& context);
}
