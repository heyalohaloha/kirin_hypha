#pragma once
#include <cstdint>
namespace hypha::reference_ui
{
// Message-thread display intent only. It never selects, starts or stops audio.
class ReferenceGuideIntent
{
public:
    void observe (std::uint64_t editor, std::uint64_t restore) noexcept
    {
        if (editor != editor_ || restore != restore_ || editor == 0) requested_ = false;
        editor_ = editor; restore_ = restore;
    }
    void choose (int slot, std::uint64_t editor, std::uint64_t restore) noexcept
    {
        observe (editor, restore);
        requested_ = editor != 0 && slot == 2;
    }
    void clear() noexcept { requested_ = false; }
    bool checkRequested() const noexcept { return requested_; }
private:
    std::uint64_t editor_ = 0, restore_ = 0;
    bool requested_ = false;
};
}
