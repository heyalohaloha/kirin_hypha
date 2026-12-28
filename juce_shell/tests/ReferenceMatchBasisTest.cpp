#include "../src/reference_audition/ReferenceMatchBasis.h"
#include <cassert>
int main()
{
    using hypha::reference_audition::displayedMatchIsLimited;
    assert(!displayedMatchIsLimited(false, 4., 0.));
    assert(!displayedMatchIsLimited(true, 0., 0.));
    assert(!displayedMatchIsLimited(true, 0.05, -0.5));
    assert(displayedMatchIsLimited(true, 4., 0.));
    assert(displayedMatchIsLimited(true, 0., -0.51));
}
