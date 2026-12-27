// Included in PostAppWinCapture.cpp's anonymous namespace, after activeForRanking.
// Listing-only resolution. No capture or volume authorization is granted here.
namespace minimized_listing
{
using AppId = std::array<wchar_t,256>;
bool validId(const AppId& id) noexcept
{
    const auto* p=std::wcschr(id.data(),L'!');
    return p && p!=id.data() && p[1] && !std::wcschr(p+1,L'!')
        && !std::wcspbrk(id.data(),L"\\/:*?\"<>|\r\n\t");
}
bool frameId(HWND window,AppId& out) noexcept
{
    ComPtr<IPropertyStore> store;
    if(FAILED(SHGetPropertyStoreForWindow(window,IID_PPV_ARGS(store.GetAddressOf())))||!store) return false;
    PROPVARIANT v {};
    const auto hr=store->GetValue(PKEY_AppUserModel_ID,&v);
    bool ok=false;
    if(SUCCEEDED(hr)&&v.vt==VT_LPWSTR&&v.pwszVal)
    {
        std::size_t n=0; while(n<out.size()&&v.pwszVal[n])++n;
        if(n>0&&n<out.size()){std::copy_n(v.pwszVal,n,out.begin());ok=validId(out);}
    }
    PropVariantClear(&v);
    return ok;
}
bool processId(HANDLE h,AppId& out) noexcept
{
    UINT32 package=0;
    if(GetPackageFullName(h,&package,nullptr)!=ERROR_INSUFFICIENT_BUFFER||package<2) return false;
    UINT32 n=0;
    if(GetApplicationUserModelId(h,&n,nullptr)!=ERROR_INSUFFICIENT_BUFFER||n<4||n>out.size()) return false;
    const auto size=n;
    return GetApplicationUserModelId(h,&n,out.data())==ERROR_SUCCESS&&n==size&&out[n-1]==0
        &&std::wcslen(out.data())==n-1&&validId(out);
}
bool broker(const win_running::Window& window,const win_running::Exclusions& excluded,std::uint64_t& born)
{
    Handle owner;
    // Reject a spoofed class name, self, foreign-session and unknown frame owner.
    return win_running::isClass(window.frame,L"ApplicationFrameWindow")
        &&win_running::thisSession(window.owner)&&identify(window.owner,owner,born)
        &&excluded.systemRoot.isNotEmpty()
        &&localPath(owner.value).equalsIgnoreCase(excluded.systemRoot+"System32\\ApplicationFrameHost.exe");
}
bool current(const win_running::Window& window,const win_running::Exclusions& excluded,std::uint64_t expectedBirth)
{
    Handle process;std::uint64_t born=0,frameBorn=0;AppId a {},b {};
    return window.current()&&broker(window,excluded,frameBorn)&&frameBorn==window.frameBirth
        &&frameId(window.frame,a)&&identify(window.pid,process,born)&&born==expectedBirth
        &&processId(process.value,b)&&a==b;
}
bool resolve(win_running::Window& window,const win_running::Exclusions& excluded,
             const std::vector<win_running::Identity>& singleAudio)
{
    if(!window.needsPackagedResolution||!window.frameCurrent()||!IsIconic(window.frame)) return false;
    AppId id {};
    if(!broker(window,excluded,window.frameBirth)||!frameId(window.frame,id)) return false;
    // Snapshot only process IDs for an already eligible frame. Match its exact
    // packaged ID; unrelated processes are never listed or persisted.
    std::vector<win_minimized::Candidate> candidates;
    struct Snapshot { HANDLE h=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0); ~Snapshot(){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);} } snap;
    if(snap.h==INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W entry {};entry.dwSize=sizeof(entry);
    if(!Process32FirstW(snap.h,&entry)) return false;
    do {
        const auto pid=entry.th32ProcessID;
        if(pid<=1||pid==window.owner||!win_running::thisSession(pid))continue;
        Handle process;std::uint64_t born=0;
        if(!identify(pid,process,born)) continue;
        AppId same {};
        if(!processId(process.value,same)||id!=same)continue;
        const auto allowed=!excluded.excludes(pid,localPath(process.value));
        const auto active=std::any_of(singleAudio.begin(),singleAudio.end(),[&](const auto& a){return a.pid==pid&&a.birth==born;});
        candidates.push_back({pid,born,true,allowed,active});
    }while(Process32NextW(snap.h,&entry));
    if(GetLastError()!=ERROR_NO_MORE_FILES)return false;
    const auto selected=win_minimized::choose(candidates.data(),candidates.size());
    if(!selected.pid)return false;
    Handle process;std::uint64_t born=0;AppId now {},again {};
    if(!window.frameCurrent()||!IsIconic(window.frame)||!frameId(window.frame,now)||now!=id
        ||!identify(selected.pid,process,born)||born!=selected.birth
        ||!processId(process.value,again)||again!=id)return false;
    std::uint64_t frameBorn=0;
    if(!broker(window,excluded,frameBorn)||frameBorn!=window.frameBirth)return false;
    window.pid=selected.pid;
    return window.current();
}
}
