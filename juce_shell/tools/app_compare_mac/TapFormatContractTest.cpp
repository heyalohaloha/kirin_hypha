#include "TapWireAdapter.h"
#include "HelperLaunchContract.h"
#include "HelperAckProof.h"
#include <array>
#include <algorithm>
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
int main(int argc, const char* argv[])
{
    constexpr ProcessIdentity selected {42,12345,76,500};
    static_assert(sameOwnedProcess(selected, selected));
    static_assert(!sameOwnedProcess(selected, {42,12345,77,500})); // reused PID, same second
    static_assert(!sameOwnedProcess(selected, {42,12346,76,500})); // reused PID, another second
    static_assert(!sameOwnedProcess(selected, {42,12345,76,1}));   // launcher gone
    static_assert(!sameOwnedProcess(selected, {}));                // process exited or unreadable
    static_assert(!sameOwnedProcess({42,12345,76,0},{42,12345,76,0}));
    if (argc == 2 && std::strcmp(argv[1], "--identity-only") == 0)
        return sameOwnedProcess(selected, selected) && !sameOwnedProcess(selected, {42,12345,77,500})
            && !sameOwnedProcess(selected, {42,12345,76,1}) && !sameOwnedProcess(selected, {}) ? 0 : 25;
    const char* launch[] = {"helper", "--receiver-fd", "3", "--source-pid", "42", "--isolate-qa-source"};
    const auto parsed = parseQaLaunch(6, launch);
    if (!parsed || parsed.receiverFd != 3 || parsed.sourcePid != 42
        || parseQaLaunch(5, launch)) return 6;
    launch[5] = "--allow-direct-audio";
    if (parseQaLaunch(6, launch)) return 7;
    launch[5] = "--isolate-qa-source";
    launch[2] = "2";
    if (parseQaLaunch(6, launch)) return 8;
    launch[2] = "3";
    launch[4] = "2147483648";
    if (parseQaLaunch(6, launch)) return 9;
    launch[4] = " 42";
    if (parseQaLaunch(6, launch)) return 10;
    launch[4] = "1";
    if (parseQaLaunch(6, launch)) return 11;
    using Event = HelperAckProof::Event;
    HelperAckProof proof;
    proof.reset({1,2,3,4});
    wire::Control ack{{1,2,3,4},wire::ControlEvent::ack,wire::State::idle,wire::Cause::none,wire::Ack::received};
    if (proof.accept(ack,false)!=Event::receipt || proof.confirmedE() || proof.confirmedA()) return 12;
    ack.ack=wire::Ack::eOutput; ack.state=wire::State::audioValid;
    if (proof.accept(ack,false)!=Event::invalid || proof.confirmedE()) return 13;
    auto stale=ack; stale.identity.formatGeneration=1;
    if (proof.accept(stale,true)!=Event::stale || proof.confirmedE()) return 14;
    if (proof.accept(ack,true)!=Event::eOutput || !proof.confirmedE() || proof.confirmedA()) return 15;
    ack.ack=wire::Ack::aRestored; ack.state=wire::State::interrupted;
    if (proof.accept(ack,true)!=Event::aRestored || proof.confirmedE() || !proof.confirmedA()) return 16;
    ack.ack=wire::Ack::directRestored;
    if (proof.accept(ack,true)!=Event::invalid) return 17;
    proof.invalidate();
    if (proof.confirmedE() || proof.confirmedA()) return 18;
    if (helperLeaseExpired(100,100) || helperLeaseExpired(1'000'000'099,100)
        || !helperLeaseExpired(1'000'000'100,100) || !helperLeaseExpired(1'000'000'101,100)
        || !helperLeaseExpired(99,100)) return 24;
    using Read = HelperAckFraming::Read;
    HelperAckFraming framing;
    constexpr auto payloadBytes = HelperAckFraming::payloadBytes;
    std::array<std::uint8_t, 4 + payloadBytes> framed{};
    wire::store32(framed.data(), static_cast<std::uint32_t>(payloadBytes));
    if (!wire::writeEnvelope(framed.data()+4,payloadBytes,wire::Kind::control,{1,2,3,4},wire::controlBytes)) return 19;
    framed[4+wire::headerBytes]=static_cast<std::uint8_t>(wire::ControlEvent::ack);
    framed[4+wire::headerBytes+3]=static_cast<std::uint8_t>(wire::Ack::received);
    for (const auto split : {std::size_t{1},std::size_t{4},framed.size()-1})
    {
        std::copy_n(framed.data(), split, framing.writeAt());
        if (framing.received(split)!=Read::partial || framing.remaining()!=framed.size()-split) return 20;
        std::copy_n(framed.data()+split, framed.size()-split, framing.writeAt());
        if (framing.received(framed.size()-split)!=Read::complete || framing.remaining()!=framed.size()) return 21;
        wire::Control parsedAck {};
        if (wire::decodeControl(framing.frame(),payloadBytes,parsedAck)!=wire::Error::none
            || parsedAck.ack!=wire::Ack::received || parsedAck.identity.generation!=3) return 22;
    }
    wire::store32(framed.data(),static_cast<std::uint32_t>(payloadBytes-1));
    std::copy_n(framed.data(),4,framing.writeAt());
    if (framing.received(4)!=Read::invalid || framing.remaining()!=0 || framing.received(1)!=Read::invalid) return 23;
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
