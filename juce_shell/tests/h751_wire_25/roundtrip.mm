#include "reference_audition/ReferenceCandidatePreparationTransport.cpp"
#include "reference_audition/ReferenceVisualPreferences.h"
#include "juce-project-state-extract.h"
#include <clocale>
#include <locale>
#include <iostream>
using namespace hypha::reference_audition;
namespace {
RuntimeIdentity who{"test-only-runtime-01","37be1330-07dd-4591-8e5e-594b1c9854e3",1001,false,{}};
CandidatePreparationTarget target{"1a0b2130-07dd-4591-8e5e-594b1c9854e3","2a0b2130-07dd-4591-8e5e-594b1c9854e3",
                                  "3a0b2130-07dd-4591-8e5e-594b1c9854e3","4a0b2130-07dd-4591-8e5e-594b1c9854e3"};
const juce::String requestId="5a0b2130-07dd-4591-8e5e-594b1c9854e3";
const juce::String hash="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
const auto filename=juce::String::fromUTF8(u8"試験 Project 🧪.bin");
}
int main(int argc,char** argv) {
    if (argc!=5) return 10;
    if (!std::setlocale(LC_ALL,argv[2])) return 11;
    std::locale::global(std::locale(argv[2]));
    const juce::File root(juce::String::fromUTF8(argv[3]));
    if (!root.isDirectory() || !root.getFileName().startsWith("TEST ONLY ")) return 12;
    const auto mode=juce::String(argv[1]), rejection=juce::String(argv[4]);
    const auto project=root.getChildFile(filename);
    const auto fun=CandidatePreparationTransport(root);
    if (mode=="send") {
        juce::XmlElement xml("TEST_ONLY_ReferencePreferences");
        VisualViewChoice{hash,1.25,12.5,false,true}.write(xml);
        juce::MemoryBlock buf; juce::h751_copyXmlToBinary(xml,buf);
        if (!project.replaceWithData(buf.getData(),buf.getSize())) return 13;
        if (!fun.writeRequest(who,7,target,369801,requestId)) return 14;
    } else if (mode=="restore") {
        juce::MemoryBlock buf;
        if (!project.loadFileAsData(buf)) return 25;
        auto parsed=juce::h751_getXmlFromBinary(buf.getData(),static_cast<int>(buf.getSize()));
        if (!parsed) return 15;
        const auto v=VisualViewChoice::read(*parsed);
        if (rejection=="invalid") return v.valid()?16:0;
        if (!v.valid() || v.sourceHash!=hash || v.start!=1.25 || v.end!=12.5 || v.follow || !v.crest) return 17;
        if (!root.getChildFile("restored-values.txt").replaceWithText(
                hypha::json_text::numberToken(v.start)+","+hypha::json_text::numberToken(v.end))) return 18;
    } else if (mode=="confirm") {
        const auto req=CandidatePreparationRequest{requestId,who,7,369801,target,{}};
        const auto ack=fun.loadAcknowledgement(req);
        if (rejection=="invalid") return ack?19:0;
        if (!ack || ack->handledAtMs!=369802 || !ack->preparedCandidate || ack->outcome!=PresetSelectionOutcome::prepared) return 20;
    } else return 21;
    return 0;
}
