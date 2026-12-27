#pragma once
#include "../HyphaRestoreInteger.h"
#include "ReferenceAuditionProtocol.h"
#include "ReferenceVisualPreferences.h"
#include "ReferenceMeasuredTarget.h"

namespace hypha::reference_audition
{
struct ReferenceChoice
{
    juce::String presetId, checkId, candidateId, cueId;
    bool valid() const
    {
        for (const auto* id : { &presetId, &checkId, &candidateId, &cueId })
            if (id->length() > 160 || (id->isNotEmpty() && ! safeId (*id))) return false;
        return (checkId.isEmpty() || presetId.isNotEmpty())
            && (candidateId.isEmpty() || checkId.isNotEmpty())
            && (cueId.isEmpty() || candidateId.isNotEmpty());
    }
    juce::String target() const { return presetId + "/" + checkId + "/" + candidateId; }
};

// A saved B choice is a control preference, never a prepared source or permission.
inline ReferenceChoice referenceSongChoiceForTarget (const juce::String& target)
{
    if (target.isEmpty()) return {};
    const auto parts = juce::StringArray::fromTokens (target, "/", {});
    if (parts.size() != 3) return {};
    const ReferenceChoice result { parts[0], parts[1], parts[2], {} };
    return result.valid() && result.candidateId.isNotEmpty() && result.target() == target ? result : ReferenceChoice {};
}

struct ReferenceComparisonSettings
{
    TargetCollection targets;
    ReferenceChoice version, check, reference;  // reference: B（REF）の曲
    bool versionAuto = false;                   // V の Version は AUTO が選んだ（AUTO が選び直せる）
    juce::String songSetId;                     // 選んでいる B SET
    VisualViewChoice visualView;
    AWindowChoices aWindows;                    // B・C の図の A の線の窓
    BalanceOverlay overlay;                     // B の Balance の ONE／ALL と出した線（前の版は読み飛ばす）
    int viewedSlot = 2;
    bool followA = false;                       // B・C の流し方：FOLLOW A（無ければ LOOP、既定）
    bool checkSong = false;                     // C の比べる値：SONG（無ければ CUE、既定）
    // 2026-10-04：A の取り込み（ACapture）と以前の Balance の表示は書かず、古い版が残したものは読み飛ばす。
    void write (juce::XmlElement& parent) const
    {
        targets.write (parent);
        auto* xml = parent.createNewChildElement ("ReferenceChoices");
        xml->setAttribute ("version", 1);
        xml->setAttribute ("viewed_slot", viewedSlot);
        xml->setAttribute ("playback", followA ? "follow_a" : "loop");
        if (checkSong) xml->setAttribute ("check_values", "song");
        const auto append = [xml] (const char* name, const ReferenceChoice& choice) {
            auto* child = xml->createNewChildElement (name);
            child->setAttribute ("preset", choice.presetId);
            child->setAttribute ("check", choice.checkId);
            child->setAttribute ("candidate", choice.candidateId);
            child->setAttribute ("cue", choice.cueId);
        };
        append ("B", version); append ("C", check); append ("REF", reference); visualView.write (*xml); aWindows.write (*xml);
        overlay.write (*xml);
        if (safeId (songSetId)) xml->getChildByName ("REF")->setAttribute ("set", songSetId);
        if (versionAuto && version.candidateId.isNotEmpty()) xml->getChildByName ("B")->setAttribute ("auto", true);
    }
    static ReferenceComparisonSettings read (const juce::XmlElement& parent)
    {
        ReferenceComparisonSettings result;
        result.targets = TargetCollection::read (parent);
        const auto* xml = parent.getChildByName ("ReferenceChoices");
        if (xml == nullptr || hypha::state_restore::savedInteger (xml->getStringAttribute ("version").toStdString()).value_or (0) != 1) return result;
        const auto readChoice = [xml] (const char* name) {
            ReferenceChoice choice;
            if (const auto* child = xml->getChildByName (name))
                choice = { child->getStringAttribute ("preset"), child->getStringAttribute ("check"),
                           child->getStringAttribute ("candidate"), child->getStringAttribute ("cue") };
            return choice.valid() ? choice : ReferenceChoice {};
        };
        result.visualView = VisualViewChoice::read (*xml);
        result.aWindows = AWindowChoices::read (*xml);
        result.overlay = BalanceOverlay::read (*xml);
        result.version = readChoice ("B"); result.check = readChoice ("C"); result.reference = readChoice ("REF");
        if (result.version.candidateId.isEmpty()) result.version = {};
        if (const auto* versionXml = xml->getChildByName ("B"))
            result.versionAuto = result.version.candidateId.isNotEmpty() && versionXml->getBoolAttribute ("auto");
        if (result.reference.candidateId.isEmpty()) result.reference = {};
        if (const auto* songs = xml->getChildByName ("REF"))
            if (safeId (songs->getStringAttribute ("set"))) result.songSetId = songs->getStringAttribute ("set");
        const auto viewed = hypha::state_restore::savedInteger (xml->getStringAttribute ("viewed_slot").toStdString()).value_or (2);
        result.viewedSlot = viewed == 1 || viewed == 3 ? viewed : 2;
        result.followA = xml->getStringAttribute ("playback") == "follow_a";  // 前の版の state と知らない値は LOOP
        result.checkSong = xml->getStringAttribute ("check_values") == "song";  // 前の版の state と知らない値は CUE
        return result;
    }
};
}
