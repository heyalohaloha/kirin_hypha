#include "../../src/HyphaNamedMatchToastScope.h"
namespace {
using namespace hypha::live_compare_ui;
using Hint = hypha::live_compare::SignalHint;
using D = DisplayTransport;
using V = NamedMatchToastView;
constexpr NamedMatchToastScope last{9,7,Hint::preSilent}, demoted{9,7,Hint::preSilent,false};
static_assert (namedMatchToastView(last,true,9,7,7,D::playing,false)==V::detailed);
static_assert (namedMatchToastView(last,true,9,7,7,D::playing,true)==V::retire);
static_assert (namedMatchToastView(last,true,9,7,7,D::unknown,true)==V::retire);
static_assert (namedMatchToastView(last,true,9,7,7,D::unknown,false)==V::generic);
static_assert (namedMatchToastView(last,true,9,7,8,D::playing,false)==V::retire);
static_assert (namedMatchToastView(last,false,9,7,7,D::playing,false)==V::retire);
static_assert (namedMatchToastView(demoted,true,9,7,7,D::playing,false)==V::generic);
static_assert (namedMatchToastView({},true,9,7,7,D::playing,true)==V::generic); // unrelated generic toast retains priority
}
