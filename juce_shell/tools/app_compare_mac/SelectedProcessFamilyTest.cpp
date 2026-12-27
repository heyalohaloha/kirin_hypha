#include "SelectedProcessFamily.h"
#include <cassert>
#include <iostream>
#include <string_view>
using namespace hypha::app_compare::mac;
static FamilyNode n(int pid,int parent,int birth,bool app=false,bool exclude=false)
{
    return {{pid,static_cast<std::uint64_t>(birth),0,static_cast<std::uint32_t>(parent)},
            {},true,app,exclude,false};
}
int main()
{
    constexpr int helper=2,host=3;
    auto app=n(10,1,10,true),child=n(11,10,11),grand=n(12,11,12);
    auto rival=n(20,1,10,true),rivalChild=n(21,20,11);
    auto detached=n(30,1,14); detached.responsible=app.identity; detached.uniqueResponsibility=true;
    auto shared=detached;shared.identity.pid=31;shared.uniqueResponsibility=false;
    auto stale=detached;stale.identity.pid=32;stale.responsible.birthSeconds++;
    auto denied=child;denied.identity.pid=33;denied.excluded=true;
    auto mismatch=child;mismatch.identity.pid=34;mismatch.sameUser=false;
    auto reused=child;reused.identity.pid=35;reused.identity.birthSeconds=9;
    auto missing=child;missing.identity.pid=36;missing.identity.parentPid=99;
    auto foreign=child;foreign.identity.pid=37;foreign.independentApplication=true;
    auto conflicting=child;conflicting.identity.pid=39;conflicting.responsible=rival.identity;conflicting.uniqueResponsibility=true;
    auto proxied=n(38,3,14);proxied.responsible=app.identity;proxied.uniqueResponsibility=true;
    std::vector<FamilyNode> tree{app,child,grand,rival,rivalChild,detached,shared,stale,denied,mismatch,reused,missing,foreign,proxied,conflicting,n(2,1,5),n(3,1,6)};
    auto ok=[&](int p){return allowedMember(tree,app.identity,helper,host,p);};
    assert(ok(10));assert(ok(11));assert(ok(12));assert(ok(30));
    for(int p: {2,3,20,21,31,32,33,34,35,36,37,38,39,99})assert(!ok(p));
    auto staleRoot=app.identity;staleRoot.birthSeconds++;
    assert(!allowedMember(tree,staleRoot,helper,host,11));
    const std::vector<FamilyAudioObject> objs{{100,app.identity,true},{101,child.identity,true},
        {102,grand.identity,true},{103,rival.identity,true},{104,shared.identity,true},
        {105,detached.identity,false},{106,stale.identity,true},{107,child.identity,true},{107,rival.identity,true}};
    auto current = currentFamilyAudioObjects(tree,objs,app.identity,helper,host);
    assert((current == std::vector<std::uint32_t>{100,101,102}));
    assert(familyChange(true,true,current,current)==FamilyChange::retain);
    assert(familyChange(true,true,current,{100,101})==FamilyChange::update);
    assert(familyChange(false,true,current,{100})==FamilyChange::retire);
    assert(familyChange(true,false,current,{100})==FamilyChange::retire);
    assert(familyChange(true,true,current,{})==FamilyChange::retire);
    auto reusedObject = objs;
    reusedObject[1].owner.birthSeconds++;
    assert((currentFamilyAudioObjects(tree,reusedObject,app.identity,helper,host)==std::vector<std::uint32_t>{100,102}));
    tree.push_back(child);assert(!ok(11));
    // Separate illustrative tree shapes; these are synthetic, not native audio evidence.
    for (auto name: {"SafariDetached","ChromeProfile","ElectronRenderer","SpotifyHelper"})
    {
        (void)name;
        auto chosen=n(100,1,100,true),other=n(200,1,100,true);
        auto audio=n(110,100,110),otherAudio=n(210,200,110);
        if (std::string_view(name)=="SafariDetached")
        {audio.identity.parentPid=1; audio.responsible=chosen.identity; audio.uniqueResponsibility=true;}
        std::vector<FamilyNode> shape{chosen,other,audio,otherAudio};
        assert(allowedMember(shape,chosen.identity,helper,host,110));
        assert(!allowedMember(shape,chosen.identity,helper,host,210));
    }
    // Chrome shape: a helper is a child the app answers for, its renderer a grandchild; a second browser
    // and its helper stay out. Without the responsibility query only real descendants remain.
    {
        auto chrome=n(300,1,100,true), service=n(310,300,101), renderer=n(311,310,102);
        auto rivalApp=n(400,1,100,true), rivalService=n(410,400,101);
        service.responsible=chrome.identity; service.uniqueResponsibility=true;
        renderer.responsible=chrome.identity; renderer.uniqueResponsibility=true;
        rivalService.responsible=rivalApp.identity; rivalService.uniqueResponsibility=true;
        std::vector<FamilyNode> shape{chrome,service,renderer,rivalApp,rivalService};
        const std::vector<FamilyAudioObject> audio{{1,service.identity,true},{2,renderer.identity,true},
            {3,rivalService.identity,true},{4,rivalApp.identity,true}};
        assert((currentFamilyAudioObjects(shape,audio,chrome.identity,helper,host)==std::vector<std::uint32_t>{1,2}));
        shape[1].responsible={}; shape[2].responsible={};
        assert((currentFamilyAudioObjects(shape,audio,chrome.identity,helper,host)==std::vector<std::uint32_t>{1,2}));
    }
    // The list's "audio is playing" mark. Safari shape: the app is silent itself and plays through a
    // detached helper (parent 1) that macOS says it is responsible for. Callers pass running objects only.
    {
        auto safari=n(500,1,100,true), gpu=n(510,1,101);
        auto rivalApp=n(600,1,100,true), rivalGpu=n(610,1,101);
        gpu.responsible=safari.identity; gpu.uniqueResponsibility=true;
        rivalGpu.responsible=rivalApp.identity; rivalGpu.uniqueResponsibility=true;
        std::vector<FamilyNode> shape{safari,gpu,rivalApp,rivalGpu};
        const std::vector<FamilyAudioObject> playing{{1,gpu.identity,true}};
        assert(familyHasRunningOutput(shape,playing,safari.identity,helper,host));
        assert(!familyHasRunningOutput(shape,playing,rivalApp.identity,helper,host));
        assert(!familyHasRunningOutput(shape,{{2,rivalGpu.identity,true}},safari.identity,helper,host));
        assert(!familyHasRunningOutput(shape,{},safari.identity,helper,host));
        // Same responsible pid, another start time: an earlier Safari's helper is not this one's.
        shape[1].responsible.birthSeconds++;
        assert(!familyHasRunningOutput(shape,playing,safari.identity,helper,host));
        shape[1].responsible=safari.identity;
        auto stale=safari.identity; stale.birthSeconds++;
        assert(!familyHasRunningOutput(shape,playing,stale,helper,host));
    }
    std::cout << "family ownership checks passed: 8 allowed, 20 rejected plus 7 object/lifecycle cases\n";
}
