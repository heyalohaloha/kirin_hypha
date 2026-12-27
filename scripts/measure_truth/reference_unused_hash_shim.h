#pragma once
#include <cstdlib>
namespace juce {
class SHA256 {public:SHA256(MemoryBlock&){} String toHexString(){std::abort();}};
}
