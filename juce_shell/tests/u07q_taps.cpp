#include "u07q/Bridge.h"
using namespace hypha::u07q;

struct Input
{
    double value = 0;
    int getNumSamples() const { return 16; }
    int getNumChannels() const { return 2; }
    double getSample (int, int) const { return value; }
};

int main()
{
    const Format f { 1, 48000, 16, 2, 2, 64 };
    Tap a, b;
    a.pcm.resize (64);
    b.pcm.resize (64);
    if (! a.append (Input { 0.125 }, f, 4, false) || ! b.append (Input {}, f, 4, true)) return 1;
    if (a.pcm[31] != 0.125f || b.pcm[31] != 0 || b.committed.load() != 32) return 2;
    if (a.append (Input {}, f, 21, false) || b.append (Input { 0.1 }, f, 20, true)) return 3;
    if (b.append (Input {}, f, 36, true)) return 4;
    return 0;
}
