#pragma once
namespace hypha::measure_file
{
enum class SavePress { ignore, stale, ready };
// Hidden/detached surface, competing modal and duplicate click are not user-facing errors.
constexpr SavePress savePress (bool post, bool showing, bool blocked, bool pending, bool current) noexcept
{
    if (!post || !showing || blocked || pending) return SavePress::ignore;
    return current ? SavePress::ready : SavePress::stale;
}
}
