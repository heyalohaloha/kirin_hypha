#pragma once

#include "../src/HyphaFeedbackLink.h"

namespace hypha::tests
{
template <class Require>
void verifyFeedbackLinkContract (Require require)
{
    using namespace feedback_link;
    require (available (true, false) && ! available (true, true)
          && ! available (false, false), "feedback is Japanese-only until wording and never during Blind");
    require (url (true, {"1.1.61", "macOS 12.7", "Host (vendor) + /", "AU"})
          == "https://kirinmastering.com/ja/feedback#p=hypha&v=1.1.61&os=macOS%2012.7&daw=Host%20%28vendor%29%20%2B%20%2F&fmt=AU",
             "approved facts are encoded in the fragment");
    require (url (false, {"1.1.61&x=z", std::string (81, 'A'), "Music 日本語", "AUV3"})
          == "https://kirinmastering.com/feedback#p=hypha", "invalid or unknown facts stay absent");
    require (url (true, {"", "  ", "Host?track=secret", "AAX"})
          == "https://kirinmastering.com/ja/feedback#p=hypha&fmt=AAX", "no injected keys or empty values");
    require (url (true, {"", "", "REAPER", ""})
           == "https://kirinmastering.com/ja/feedback#p=hypha&daw=REAPER", "DAW name without an invented version");
    require (url (true, {"", "", {}, ""})
           == "https://kirinmastering.com/ja/feedback#p=hypha", "unrecognized DAW gets no key");
    for (const auto format : { "VST3", "CLAP" })
        require (url (false, {"", "", "", format}).find (std::string ("&fmt=") + format) != std::string::npos,
                 "known format");
}
}
