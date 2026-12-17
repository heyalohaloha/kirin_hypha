#pragma once

#include <string_view>

namespace hypha::update_information
{
enum class Action : int { none = 0, hoverHelp = 10, downloadsEnglish = 21, downloadsJapanese,
                         changes, copyEnglish, copyJapanese, copyChanges,
                         osEnglish, osJapanese, copyOsEnglish, copyOsJapanese,
                         referralEnglish, referralJapanese };
enum class Outcome { ignored, blocked, opened, openFailed, copied, hoverHelpRequested };

constexpr std::string_view url (Action action) noexcept
{
    switch (action)
    {
        case Action::downloadsEnglish:
        case Action::copyEnglish: return "https://kirinmastering.com/hypha";
        case Action::downloadsJapanese:
        case Action::copyJapanese: return "https://kirinmastering.com/ja/hypha";
        case Action::changes:
        case Action::copyChanges: return "https://github.com/heyalohaloha/kirin_hypha/releases";
        case Action::osEnglish: return "https://kirinmastering.com/os?ref=hypha-plugin";
        case Action::copyOsEnglish: return "https://kirinmastering.com/os";
        case Action::osJapanese: return "https://kirinmastering.com/ja/os?ref=hypha-plugin";
        case Action::copyOsJapanese: return "https://kirinmastering.com/ja/os";
        case Action::referralEnglish: return "https://kirinmastering.com/referral?ref=hypha-plugin";
        case Action::referralJapanese: return "https://kirinmastering.com/ja/referral?ref=hypha-plugin";
        case Action::none:
        case Action::hoverHelp: return {};
    }
    return {};
}

constexpr bool osTrialMenuAvailable (bool osOwned, bool blindBusy) noexcept
{
    return ! osOwned && ! blindBusy;
}
constexpr Action osTrialAction (bool japanese) noexcept
{
    return japanese ? Action::osJapanese : Action::osEnglish;
}
constexpr std::string_view osTrialMenuLabel (bool japanese) noexcept
{
    return japanese ? u8"Kirin OSのページを開く（14日間の無料試用）"
                    : "Open the Kirin OS page (14-day free trial)";
}

constexpr bool copies (Action action) noexcept
{
    return action == Action::copyEnglish || action == Action::copyJapanese
        || action == Action::copyChanges || action == Action::copyOsEnglish
        || action == Action::copyOsJapanese;
}

constexpr Action copyAction (Action action) noexcept
{
    return action == Action::downloadsEnglish ? Action::copyEnglish
         : action == Action::downloadsJapanese ? Action::copyJapanese
         : action == Action::changes ? Action::copyChanges
         : action == Action::osEnglish ? Action::copyOsEnglish
         : action == Action::osJapanese ? Action::copyOsJapanese : Action::none;
}

// Recheck at dispatch, not just when the menu was constructed. No input can supply a URL.
template <typename Launch, typename Copy>
Outcome dispatch (Action action, bool blindBusy, Launch launch, Copy copy)
{
    if (action == Action::hoverHelp)
        return blindBusy ? Outcome::blocked : Outcome::hoverHelpRequested;
    const auto destination = url (action);
    if (destination.empty()) return Outcome::ignored;
    if (blindBusy) return Outcome::blocked;
    if (copies (action)) { copy (destination); return Outcome::copied; }
    return launch (destination) ? Outcome::opened : Outcome::openFailed;
}
}
