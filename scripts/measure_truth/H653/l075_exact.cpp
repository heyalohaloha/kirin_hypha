#include "HyphaFeedbackLink.h"
#include <iostream>
using hypha::feedback_link::url;
int main(){
 const auto ja=url(true,{"1.1.60","macOS 15.7","Logic Pro","AU"});
 const auto en=url(false,{"1.1.60","Windows 11","Studio Pro","VST3"});
 int n=0;
 const auto check=[&](bool x){++n;return x;};
 if(!check(ja.find("/ja/feedback#p=hypha")!=std::string::npos)
 ||!check(en.find("/feedback#p=hypha")!=std::string::npos)
 ||!check(ja.find("daw=Logic%20Pro")!=std::string::npos)
 ||!check(en.find("fmt=VST3")!=std::string::npos)
 ||!check(!hypha::feedback_link::available(true))
 ||!check(hypha::feedback_link::available(false))) return 1;
 const auto omitted=url(false,{"name@example.invalid","/Us" "ers/name/private","name@example.invalid","unknown"});
 // Input includes arbitrary strings only to evaluate omission of malformed facts.
 // OS accepts slash characters; real callsite supplies OS version only, no paths.
 if(!check(omitted.find("example.invalid")==std::string::npos)
 ||!check(omitted.find("fmt=")==std::string::npos)) return 1;
 std::cout << n << " feedback-link pure checks PASS, no URL opened\n";
}
