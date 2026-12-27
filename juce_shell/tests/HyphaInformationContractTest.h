#pragma once
#include <memory>

#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaUpdateContract.h"
#include "HyphaFeedbackLinkContract.h"
#include <cstdlib>
#include <iostream>

namespace hypha::tests
{
inline void verifyInformationContract()
{
    const auto require = [] (bool value, const char* message)
    {
        if (! value) { std::cerr << "Information: " << message << '\n'; std::exit (1); }
    };
    verifyFeedbackLinkContract (require);
    using namespace update_information;
    int launched = 0, copied = 0;
    const auto launch = [&] (std::string_view value)
    {
        ++launched;
        require (value.substr (0, 8) == "https://", "HTTPS only");
        require (value.find ('?') == value.npos
                 || value == "https://kirinmastering.com/os?ref=hypha-plugin"
                 || value == "https://kirinmastering.com/ja/os?ref=hypha-plugin"
                 || value == "https://kirinmastering.com/referral?ref=hypha-plugin"
                 || value == "https://kirinmastering.com/ja/referral?ref=hypha-plugin",
                 "only constant opt-in referral destinations are allowed");
        return true;
    };
    const auto copy = [&] (std::string_view) { ++copied; };
    for (const auto action : { Action::hoverHelp, Action::downloadsEnglish, Action::downloadsJapanese,
                              Action::changes, Action::copyEnglish, Action::copyJapanese,
                              Action::copyChanges, Action::osEnglish, Action::osJapanese,
                              Action::copyOsEnglish, Action::copyOsJapanese,
                              Action::referralEnglish, Action::referralJapanese })
    {
        require (dispatch (action, true, launch, copy) == Outcome::blocked, "Blind blocks dispatch");
        require (launched == 0 && copied == 0, "blocked action has no external side effect");
    }
    require (dispatch (Action::none, false, launch, copy) == Outcome::ignored, "cancel");
    require (dispatch (Action::hoverHelp, false, launch, copy) == Outcome::hoverHelpRequested,
             "hover help remains explicit and is also blocked if Blind starts after opening");
    require (dispatch (static_cast<Action> (99), false, launch, copy) == Outcome::ignored,
             "unknown action cannot become a URL");
    require (dispatch (Action::downloadsEnglish, false, launch, copy) == Outcome::opened, "open");
    require (dispatch (Action::copyJapanese, false, launch, copy) == Outcome::copied, "copy");
    require (launched == 1 && copied == 1, "one side effect per action");
    require (dispatch (Action::changes, false, [] (std::string_view) { return false; }, copy)
                 == Outcome::openFailed, "browser failure is not update success");
    require (url (Action::copyJapanese) == url (Action::downloadsJapanese), "same fallback URL");
    for (const auto action : { Action::downloadsEnglish, Action::downloadsJapanese, Action::changes })
        require (copies (copyAction (action)) && url (copyAction (action)) == url (action),
                 "unchanged product/update fallback URL");
    for (const auto action : { Action::osEnglish, Action::osJapanese })
    {
        const bool japanese = action == Action::osJapanese;
        const auto plainUrl = japanese ? "https://kirinmastering.com/ja/os" : "https://kirinmastering.com/os";
        require (osTrialAction (japanese) == action && url (copyAction (action)) == plainUrl,
                 "locale and untagged clipboard");
        require (url (action) == (japanese ? "https://kirinmastering.com/ja/os?ref=hypha-plugin"
                                            : "https://kirinmastering.com/os?ref=hypha-plugin"), "tagged browser");
        require (dispatch (action, false, launch, copy) == Outcome::opened, "explicit open");
        require (dispatch (copyAction (action), false, launch, [&] (auto target)
            { require (target == plainUrl, "clipboard has no referral"); }) == Outcome::copied, "explicit copy");
    }
    for (const auto action : { Action::referralEnglish, Action::referralJapanese })
    {
        const auto target = action == Action::referralJapanese
            ? "https://kirinmastering.com/ja/referral?ref=hypha-plugin"
            : "https://kirinmastering.com/referral?ref=hypha-plugin";
        require (url (action) == target && ! copies (action) && copyAction (action) == Action::none,
                 "referral uses an exact URL and offers no clipboard action");
        const auto launchesBefore = launched, copiesBefore = copied;
        require (dispatch (action, false, [&] (auto value) { return value == target && launch (value); }, copy)
                     == Outcome::opened, "referral opens the matching locale");
        require (dispatch (action, false, [] (auto) { return false; }, copy) == Outcome::openFailed,
                 "failed browser launch is reported");
        require (launched == launchesBefore + 1 && copied == copiesBefore,
                 "explicit referral opens exactly once and does not copy");
    }
    require (osTrialMenuAvailable (false, false) && ! osTrialMenuAvailable (true, false)
             && ! osTrialMenuAvailable (false, true) && ! osTrialMenuAvailable (true, true), "license and BLIND visibility");
    require (osTrialMenuLabel (false) == "Open the Kirin OS page (14-day free trial)", "English caption");
    require (osTrialMenuLabel (true) == u8"Kirin OSのページを開く（14日間の無料試用）", "Japanese caption");

    for (const auto role : { observatory::Role::pre, observatory::Role::post })
        for (int width = 300; width <= 900; width += 15)
        {
            const std::unique_ptr<observatory::View> viewHeap (new observatory::View(role));
            auto& view = *viewHeap;
            view.setSize (width, width * 2 / 3);
            view.setReferenceOwned (false);
            auto& anchor = view.informationAnchor();
            require (anchor.isVisible() && anchor.isEnabled(), "all sizes / no license / no pair");
            require (anchor.getWantsKeyboardFocus(), "keyboard entry");
            require (anchor.getTitle() == "Hypha information", "accessible name");
            require (! anchor.getDescription().containsIgnoreCase ("hover"), "information AX description names only its available menu content");
            require (anchor.getWidth() >= 60 && anchor.getHeight() >= 20, "usable target");
            require (view.getLocalBounds().contains (anchor.getBounds()), "inside shell");
            require (! anchor.getBounds().intersects (view.connectionBounds()), "no pair overlap");
            for (auto* child : view.getChildren())
                if (child != &anchor && child->isVisible())
                    require (! anchor.getBounds().intersects (child->getBounds()), "no control overlap");
            bool invoked = false;
            view.onInformation = [&] { invoked = true; };
            auto* button = dynamic_cast<juce::Button*> (&anchor);
            require (button != nullptr, "native button semantics");
            button->onClick();
            require (invoked, "common action wiring");
        }
}
}
