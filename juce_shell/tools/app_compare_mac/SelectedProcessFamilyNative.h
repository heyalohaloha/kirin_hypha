#pragma once
// Objective-C++ only, included by SelectedProcessTap.mm and the picker list. Reads which Core Audio process objects belong to
// the one picked application: itself, its descendants, and processes macOS says it is responsible for
// (Safari plays through com.apple.WebKit.GPU, parent pid 1). Membership is decided by
// SelectedProcessFamily.h; anything unreadable is left out, never guessed from a name or bundle.
#import <AppKit/AppKit.h>
#import <CoreAudio/CoreAudio.h>
#include "SelectedProcessFamily.h"
#include <dlfcn.h>
#include <libproc.h>
#include <sys/proc_info.h>
#include <unistd.h>
#include <map>
#include <optional>
#include <vector>

namespace hypha::app_compare::mac::native_family
{
// libquarantine's responsibility query is not in the public SDK. Absent: only real descendants are found.
inline int responsibleFor(int pid) noexcept
{
    using Query = pid_t (*)(pid_t);
    static const auto query = reinterpret_cast<Query>(dlsym(RTLD_DEFAULT, "responsibility_get_pid_responsible_for_pid"));
    return query == nullptr ? 0 : static_cast<int>(query(pid));
}

inline ProcessIdentity identityOf(int pid) noexcept
{
    proc_bsdinfo info{};
    if (pid <= 1 || proc_pidinfo(pid, PROC_PIDTBSDINFO, 0, &info, sizeof(info)) != sizeof(info)
        || info.pbi_uid != geteuid() || info.pbi_start_tvsec == 0)
        return {};
    return {pid, info.pbi_start_tvsec, static_cast<std::uint32_t>(info.pbi_start_tvusec), info.pbi_ppid};
}

// What the OS says about one process. Read once per pid, so asking about every listed application
// does not ask the OS about the same audio processes again.
struct ProcessFacts
{
    ProcessIdentity identity{};
    bool regularApplication = false;
    int claim = 0;
    ProcessIdentity claimIdentity{};
};
using FactCache = std::map<int, ProcessFacts>;

inline const ProcessFacts& factsOf(FactCache& cache, int pid)
{
    const auto found = cache.find(pid);
    if (found != cache.end()) return found->second;
    ProcessFacts facts;
    facts.identity = identityOf(pid);
    NSRunningApplication* app = [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
    facts.regularApplication = app != nil && app.activationPolicy == NSApplicationActivationPolicyRegular;
    facts.claim = responsibleFor(pid);
    if (facts.claim > 1 && facts.claim != pid) facts.claimIdentity = identityOf(facts.claim);
    return cache.emplace(pid, facts).first->second;
}

// The process and each ancestor up to launchd. rootClaim is whoever is responsible for the picked app
// itself (another app, if it was started from one): that says nothing about its children.
inline void addChain(std::vector<FamilyNode>& nodes, FactCache& cache, int pid, int root, int rootClaim,
                     int helper, int host)
{
    for (int hop = 0; hop < 64 && pid > 1; ++hop)
    {
        if (uniqueNode(nodes, pid) != nullptr) return;
        const auto& facts = factsOf(cache, pid);
        FamilyNode node;
        node.identity = facts.identity;
        if (node.identity.pid != pid) return;
        node.sameUser = true;
        node.excluded = pid == helper || pid == host;
        if (pid != root)
        {
            node.independentApplication = facts.regularApplication;
            const auto claim = facts.claim;
            if (claim > 1 && claim != pid && (claim == root || claim != rootClaim))
            {
                node.responsible = facts.claimIdentity;
                node.uniqueResponsibility = node.responsible.pid == claim;
                if (! node.uniqueResponsibility) node.responsible.pid = claim; // unreadable owner: rejected
            }
        }
        nodes.push_back(node);
        pid = static_cast<int>(node.identity.parentPid);
    }
}

// Every audio process object with its pid; nullopt when the list is unreadable.
API_AVAILABLE(macos(14.2))
inline std::optional<std::vector<std::pair<AudioObjectID, int>>> audioProcessObjects()
{
    const AudioObjectPropertyAddress list{kAudioHardwarePropertyProcessObjectList,
        kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    const AudioObjectPropertyAddress owner{kAudioProcessPropertyPID,
        kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    UInt32 bytes = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &list, 0, nullptr, &bytes) != noErr)
        return std::nullopt;
    std::vector<AudioObjectID> ids(bytes / sizeof(AudioObjectID));
    if (! ids.empty() && AudioObjectGetPropertyData(kAudioObjectSystemObject, &list, 0, nullptr,
            &bytes, ids.data()) != noErr)
        return std::nullopt;
    ids.resize(bytes / sizeof(AudioObjectID));
    std::vector<std::pair<AudioObjectID, int>> objects;
    for (const auto id : ids)
    {
        pid_t pid = 0;
        UInt32 size = sizeof(pid);
        if (AudioObjectGetPropertyData(id, &owner, 0, nullptr, &size, &pid) != noErr || pid <= 1) continue;
        objects.emplace_back(id, pid);
    }
    return objects;
}

// The picker's snapshot: the audio process list is read once when the list opens, then each listed
// application is matched against the objects that are running output.
class RunningOutput
{
public:
    API_AVAILABLE(macos(14.2))
    void read()
    {
        running.clear();
        const AudioObjectPropertyAddress output{kAudioProcessPropertyIsRunningOutput,
            kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
        const auto objects = audioProcessObjects();
        if (! objects) return;
        for (const auto& [id, pid] : *objects)
        {
            UInt32 value = 0;
            UInt32 size = sizeof(value);
            if (AudioObjectGetPropertyData(id, &output, 0, nullptr, &size, &value) == noErr
                && size == sizeof(value) && value != 0)
                running.emplace_back(id, pid);
        }
    }
    bool playing(ProcessIdentity selected, int host)
    {
        if (running.empty()) return false;
        const int helper = getpid();
        const int rootClaim = responsibleFor(selected.pid);
        std::vector<FamilyNode> nodes;
        std::vector<FamilyAudioObject> family;
        addChain(nodes, cache, selected.pid, selected.pid, rootClaim, helper, host);
        for (const auto& [id, pid] : running)
        {
            addChain(nodes, cache, pid, selected.pid, rootClaim, helper, host);
            if (const auto* node = uniqueNode(nodes, pid)) family.push_back({id, node->identity, true});
        }
        return familyHasRunningOutput(nodes, family, selected, helper, host);
    }

private:
    std::vector<std::pair<AudioObjectID, int>> running;
    FactCache cache;
};

// Sorted object ids of the picked application's family; empty when none is current; nullopt when unreadable.
API_AVAILABLE(macos(14.2))
inline std::optional<std::vector<std::uint32_t>> familyAudioObjects(ProcessIdentity selected, int host) noexcept
{
    try
    {
        const auto ids = audioProcessObjects();
        if (! ids) return std::nullopt;
        const int helper = getpid();
        const int rootClaim = responsibleFor(selected.pid);
        FactCache cache;
        std::vector<FamilyNode> nodes;
        std::vector<FamilyAudioObject> objects;
        addChain(nodes, cache, selected.pid, selected.pid, rootClaim, helper, host);
        for (const auto& [id, pid] : *ids)
        {
            addChain(nodes, cache, pid, selected.pid, rootClaim, helper, host);
            if (const auto* node = uniqueNode(nodes, pid)) objects.push_back({id, node->identity, true});
        }
        return currentFamilyAudioObjects(nodes, objects, selected, helper, host);
    }
    catch (...) { return std::nullopt; }
}

inline NSArray<NSNumber*>* objectNumbers(const std::vector<std::uint32_t>& ids)
{
    NSMutableArray<NSNumber*>* numbers = [NSMutableArray arrayWithCapacity:ids.size()];
    for (const auto id : ids) [numbers addObject:@(id)];
    return numbers;
}
}
