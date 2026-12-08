#include "TapWireAdapter.h"
#include <array>
using namespace hypha::app_compare::mac;
static_assert(framesForBytes({44100, 2}, 16) == 2);
static_assert(framesForBytes({48000, 2}, 16) == 2);
static_assert(framesForBytes({96000, 2}, 16) == 2);
static_assert(framesForBytes({48000, 1}, 16) == 4);
static_assert(framesForBytes({48000, 2}, 15) == 0);
static_assert(framesForBytes({48000, 2}, 0) == 0);
static_assert(framesForBytes({48000, 2}, 4097 * 8) == 0);
static_assert(framesForBytes({192000, 2}, 16) == 0);
static_assert(framesForBytes({48000, 3}, 24) == 0);
int main()
{
    for (const auto rate : {44100u, 48000u, 96000u})
        for (const auto channels : {1u, 2u})
        {
            TapWireAdapter encode{{17, 19, 7, 1}, 3, 125, 3};
            std::array<std::uint8_t, wire::headerBytes + wire::audioHeaderBytes + 32> bytes{};
            const float sample[]{0.125f, -0.125f, 0.25f, -0.25f};
            TapBlock block{{rate, channels}, sample, 2, 6, 7};
            auto size = encode.encode(block, bytes.data(), bytes.size());
            wire::Audio read{};
            if (wire::decodeAudio(bytes.data(), size, read) != wire::Error::none
                || read.sequence != 1 || read.firstFrame != 0 || read.rateHz != rate
                || read.layout != (channels == 1 ? wire::Layout::mono : wire::Layout::stereoLR)
                || read.captureNs != 250 || read.clockDomain != 3 || read.hasGap
                || wire::load32(read.pcm) != 0x3e000000)
                return 1;
            block.captureHostTicks = 9;
            size = encode.encode(block, bytes.data(), bytes.size());
            if (wire::decodeAudio(bytes.data(), size, read) != wire::Error::none
                || read.sequence != 2 || read.firstFrame != 2)
                return 2;
            block.generation = 8;
            if (encode.encode(block, bytes.data(), bytes.size()) != 0 || !encode.invalid)
                return 3;
            for (auto byte : bytes)
                if (byte != 0)
                    return 5;
            block.generation = 7;
            if (encode.encode(block, bytes.data(), bytes.size()) != 0)
                return 4;
        }
}
