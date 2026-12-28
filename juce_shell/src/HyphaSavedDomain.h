#pragma once
// Included at the end of HyphaObservatoryContract.h: reading the saved view tokens of a project.
#include <string_view>

namespace hypha::observatory
{
// Saved writer tokens are one exact digit. Unknown/malformed domain is not
// a valid legacy LEVEL token and must not activate the POST Measure extension.
constexpr Domain savedDomainFromTokens(Role role,std::string_view domain,std::string_view postPage) noexcept
{
    if(domain.size()!=1 || domain[0]<'0' || domain[0]>'5') return Domain::level;
    const auto raw=static_cast<std::uint8_t>(domain[0]-'0');
    if(role==Role::post && raw==stateValue(Domain::level) && postPage=="measure") return Domain::measure;
    return domainFromState(role,raw);
}
}
