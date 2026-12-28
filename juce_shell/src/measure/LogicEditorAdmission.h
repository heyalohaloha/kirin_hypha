#pragma once
namespace hypha::measure_face
{
// Fixed order/lazy observations: retain the original short circuit and do not inspect a hidden panel.
template<class Request, class Visible, class Current, class Ready, class Revision, class AutoPage, class SignalPage>
constexpr const char* editorRefusal (const Request& r, Visible visible, Current generation, Ready ready,
                                      Revision revision, AutoPage autoPage, SignalPage signalPage)
{
    if (!visible()) return "editor_hidden_or_blind";
    if (!r.generation) return "editor_no_generation";
    if (r.generation != generation()) return "editor_generation_changed";
    if (!ready()) return "editor_not_ready";
    if (revision() != r.revision) return "editor_mode_changed";
    if (r.automatic ? (!autoPage() || r.signal.has_value())
                    : (!signalPage() || !r.signal || !r.signal->usable()))
        return "editor_page_or_plan_changed";
    return nullptr;
}
}
