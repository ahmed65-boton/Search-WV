#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl.h>
#include <gdiplus.h>
#include <WebView2.h>

// SWV_SCROLL_V2
extern "C" DWORD swv_mode_flags(void);
#include <WebView2EnvironmentOptions.h>
#include <cwchar>
#include <utility>
#include "login_suggestions.h"
#include <string>
#include <map>
#include <memory>
#include <set>
#include <new>
#include "ui.h"
#include "swv_menu.h"
#include <vector>
#include <cwctype>
#include <algorithm>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

struct Tab {
    int id=0;
    bool starting=false;
    bool closed=false;
    bool showing=false;

    ULONGLONG perfHidden=0;
    ULONGLONG perfRetry=0;
    bool suspending=false;
    bool needsProfile=false;
    int opener=0;
    bool muted=false,recovering=false;
    ULONGLONG lastCrash=0,iconSerial=0,navId=0;
    std::wstring lastURL;
    std::vector<ComPtr<ICoreWebView2DownloadOperation>> transfers;
    bool parked=false, ready=false;
    bool sleeping=false;
    unsigned long long lastUse=0;
    HWND list=nullptr, status=nullptr, focusFrom=nullptr;

    std::wstring pending=L"about:blank";

    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> web;

    ComPtr<ICoreWebView2NewWindowRequestedEventArgs> popup;
    ComPtr<ICoreWebView2Deferral> deferral;

    ComPtr<ICoreWebView2Find> find;
    bool findWired=false;
    EventRegistrationToken findCountToken{},findActiveToken{};
    bool reader=false;
};

static HWND parent;
static ComPtr<ICoreWebView2Environment> env;
static std::map<int,std::shared_ptr<Tab>> tabs;

static DWORD startup=0, idleMode=1, keepCount=0;
static bool lowMemory=true;
static bool swvAdaptive=true;
static bool swvConserve=false;
static bool swvGaming=false;
static unsigned long long tick=0;
static std::wstring switches;
static ComPtr<ICoreWebView2Controller> spare;

extern "C" void view_tuning(const DWORD* p,BOOL experiments) {
    startup=p[P_START];
    idleMode=p[P_IDLE]>2?2:p[P_IDLE];
    keepCount=p[P_KEEP]==2?3:p[P_KEEP];
    lowMemory=p[P_MEMORY]!=0;
    swvGaming=(swv_mode_flags()&2)!=0;
    switches.clear();
    if(swvGaming) {
        switches=L"--renderer-process-limit=1 --disable-background-networking --disable-component-update --disable-sync --disable-features=Translate,OptimizationHints,MediaRouter,AutofillServerCommunication,BackgroundNetworking";
    }
    if(!experiments)return;
    if(p[P_LIMIT])switches=p[P_LIMIT]==1?L"--renderer-process-limit=2":L"--renderer-process-limit=4";
    if(p[P_TRANSLATE]||p[P_HINTS]) {
        if(!switches.empty())switches+=L" ";
        switches+=L"--disable-features=";
        if(p[P_TRANSLATE])switches+=L"Translate";
        if(p[P_TRANSLATE]&&p[P_HINTS])switches+=L",";
        if(p[P_HINTS])switches+=L"OptimizationHints";
    }
}

static bool booting=false;
static bool nativePasswords=false;
static bool profileDirty=true;
static ComPtr<ICoreWebView2Profile> sessionProfile;
static int active=1;
static int theme=0;
static double zoomFactor=1.0;
static bool closing=false;
static int pendingClearKind=0;
static std::shared_ptr<Tab> current();

static void save_session();
static bool session_url(const std::wstring& url){
    if(url.size()>8191||url.find_first_of(L"\r\n\t")!=std::wstring::npos)return false;
    if(url.rfind(L"https://",0)==0)return url.size()>8;
    if(url.rfind(L"http://",0)==0)return url.size()>7;
    return url.rfind(L"ftp://",0)==0&&url.size()>6;
}

static std::wstring reader_host(const std::wstring& url) {
    size_t colon=url.find(L':');
    if(colon==std::wstring::npos)return {};
    size_t start=url.find(L"//",colon);
    if(start==std::wstring::npos)return {};
    start+=2;
    size_t end=url.find_first_of(L"/ ?#",start);
    std::wstring host=url.substr(start,end==std::wstring::npos?end:end-start);
    for(auto& ch:host)ch=(wchar_t)towlower(ch);
    return host;
}

static bool reader_preferred(const std::wstring& host) {
    if(host.empty()||swv_private())return false;
    DWORD value=0,bytes=sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER,L"Software\\Search WV\\ReaderSites",
        host.c_str(),RRF_RT_REG_DWORD,nullptr,&value,&bytes)==ERROR_SUCCESS&&value!=0;
}

static void reader_preference(const std::wstring& host,bool enabled) {
    if(host.empty()||swv_private())return;
    HKEY key=nullptr;
    if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Search WV\\ReaderSites",0,nullptr,
        0,KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS)return;
    DWORD value=enabled?1:0;
    if(enabled)RegSetValueExW(key,host.c_str(),0,REG_DWORD,(const BYTE*)&value,sizeof(value));
    else RegDeleteValueW(key,host.c_str());
    RegCloseKey(key);
}

static void reader_execute(const std::shared_ptr<Tab>& tab,bool enable) {
    if(!tab||!tab->web)return;

    std::wstring script;
    if(enable) {
        bool dark=(theme==2);
        if(theme==0) {
            DWORD light=1,size=sizeof(light);
            RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&size);
            dark=!light;
        }
        const wchar_t* bg=dark?L"#0c1114":L"#f5f7f8";
        const wchar_t* fg=dark?L"#dce6e8":L"#1b272b";
        const wchar_t* accent=dark?L"#86bbaf":L"#237566";

        script=L"(function(){"
        L"if(window.__swvReader)return;"
        L"var candidates=Array.from(document.querySelectorAll('article,main,[role=main],.post,.entry-content,.article'));"
        L"var source=candidates.sort(function(a,b){return b.innerText.length-a.innerText.length;})[0]||document.body;"
        L"if(!source)return;"
        L"window.__swvReader={body:document.body.innerHTML};"
        L"var clone=source.cloneNode(true);"
        L"clone.querySelectorAll('nav,aside,header,footer,form,button,script,style,[role=navigation],[role=banner],[role=complementary],.ad,.ads,.advert,.cookie,.newsletter,.share,.social').forEach(function(n){n.remove();});"
        L"var title=document.querySelector('h1')?document.querySelector('h1').innerText:(document.title||'');"
        L"var escape=document.createElement('span');escape.textContent=title;"
        L"document.body.innerHTML='<main id=\"swv-reader\"><article><h1>'+escape.innerHTML+'</h1>'+clone.innerHTML+'</article></main>';"
        L"var style=document.createElement('style');style.id='swv-reader-style';"
        L"style.textContent='html,body{margin:0!important;padding:0!important;background:"+std::wstring(bg)+
        L"!important;color:"+std::wstring(fg)+L"!important}body>*:not(#swv-reader){display:none!important}"
        L"#swv-reader{min-height:100vh;box-sizing:border-box;padding:72px 24px 96px;background:"+std::wstring(bg)+
        L"!important}#swv-reader article{max-width:760px;margin:auto;font-family:Georgia,Segoe UI,serif;font-size:21px;line-height:1.72}"
        L"#swv-reader h1{font-family:Segoe UI,Arial,sans-serif;font-size:42px;line-height:1.12;margin:0 0 32px;font-weight:700}"
        L"#swv-reader h2,#swv-reader h3{font-family:Segoe UI,Arial,sans-serif;line-height:1.25;margin-top:1.4em}"
        L"#swv-reader p{margin:0 0 1.15em}#swv-reader img,video,pre,figure{max-width:100%!important;height:auto!important}"
        L"#swv-reader a{color:"+std::wstring(accent)+L"!important}#swv-reader pre{overflow:auto;padding:16px;border-radius:12px}';"
        L"document.head.appendChild(style);"
        L"window.scrollTo(0,0);})();";
    } else {
        script=L"(function(){if(!window.__swvReader)return;var s=document.getElementById('swv-reader-style');if(s)s.remove();document.body.innerHTML=window.__swvReader.body;delete window.__swvReader;window.scrollTo(0,0);})();";
    }

    tab->reader=enable;
    tab->web->ExecuteScript(script.c_str(),nullptr);
}

static void reader_apply_preference(const std::shared_ptr<Tab>& tab) {
    if(!tab||!tab->web)return;
    std::wstring url;
    LPWSTR raw=nullptr;
    if(SUCCEEDED(tab->web->get_Source(&raw))&&raw){url=raw;CoTaskMemFree(raw);}
    std::wstring host=reader_host(url);
    bool enabled=reader_preferred(host);
    if(enabled!=tab->reader)reader_execute(tab,enabled);
}

extern "C" void view_reader_toggle(void) {
    auto tab=current();
    if(!tab||!tab->web||closing)return;
    std::wstring url,host;
    LPWSTR raw=nullptr;
    if(SUCCEEDED(tab->web->get_Source(&raw))&&raw){url=raw;CoTaskMemFree(raw);}
    host=reader_host(url);
    bool enabled=!tab->reader;
    reader_execute(tab,enabled);
    reader_preference(host,enabled);
}

extern "C" BOOL view_reader_enabled(void) {
    auto tab=current();
    return tab&&tab->reader?TRUE:FALSE;
}

static BOOL visible=TRUE;
static bool finished=false;

static RECT bounds={0,86,1000,700};

static std::wstring session;
static std::wstring profileFolder;
static std::wstring downloadFolder;

static HANDLE sessionLock=INVALID_HANDLE_VALUE;

static std::shared_ptr<Tab> find_tab(int id) {
    auto i=tabs.find(id);
    return i==tabs.end()?nullptr:i->second;
}

static std::shared_ptr<Tab> current() {
    return find_tab(active);
}

static void remove_session(const std::wstring &path) {
    if(path.empty())return;

    std::wstring source=path;
    source.push_back(L'\0');

    SHFILEOPSTRUCTW op={};
    op.wFunc=FO_DELETE;
    op.pFrom=source.c_str();
    op.fFlags=FOF_NOCONFIRMATION|FOF_NOERRORUI|FOF_SILENT;

    SHFileOperationW(&op);
}

static std::wstring make_session() {
    wchar_t temp[MAX_PATH]={0};

    if(!GetTempPathW(MAX_PATH,temp))return {};

    std::wstring root=std::wstring(temp)+L"Search WV";
    CreateDirectoryW(root.c_str(),nullptr);

    WIN32_FIND_DATAW data={};

    HANDLE find=FindFirstFileW(
        (root+L"\\Session-*").c_str(),&data);

    if(find!=INVALID_HANDLE_VALUE) {
        do {
            if(!(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) ||
                (data.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT))
                continue;

            std::wstring path=root+L"\\"+data.cFileName;

            HANDLE lock=CreateFileW(
                (path+L"\\owner.lock").c_str(),
                GENERIC_READ,0,nullptr,OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL,nullptr);

            if(lock!=INVALID_HANDLE_VALUE) {
                CloseHandle(lock);
                remove_session(path);
            }

        }while(FindNextFileW(find,&data));

        FindClose(find);
    }

    GUID id={};
    wchar_t name[64]={0};

    if(FAILED(CoCreateGuid(&id)))return {};
    if(!StringFromGUID2(id,name,64))return {};

    std::wstring path=root+L"\\Session-"+name;

    if(!CreateDirectoryW(path.c_str(),nullptr))return {};

    sessionLock=CreateFileW(
        (path+L"\\owner.lock").c_str(),
        GENERIC_READ|GENERIC_WRITE,0,nullptr,CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL,nullptr);

    if(sessionLock==INVALID_HANDLE_VALUE) {
        remove_session(path);
        return {};
    }

    return path;
}

static std::wstring make_profile() {
    PWSTR local=nullptr;

    if(FAILED(SHGetKnownFolderPath(
        FOLDERID_LocalAppData,0,nullptr,&local)))
        return {};

    std::wstring path=std::wstring(local)+L"\\Search WV\\Profile";
    CoTaskMemFree(local);

    SHCreateDirectoryExW(nullptr,path.c_str(),nullptr);

    DWORD attributes=GetFileAttributesW(path.c_str());

    if(attributes==INVALID_FILE_ATTRIBUTES ||
        !(attributes&FILE_ATTRIBUTE_DIRECTORY))
        return {};

    return path;
}

static std::wstring default_downloads() {
    PWSTR path=nullptr;
    if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads,0,nullptr,&path))&&path) {
        std::wstring result=path;
        CoTaskMemFree(path);
        SHCreateDirectoryExW(nullptr,result.c_str(),nullptr);
        return result;
    }
    if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile,0,nullptr,&path))&&path) {
        std::wstring result=std::wstring(path)+L"\\Downloads";
        CoTaskMemFree(path);
        SHCreateDirectoryExW(nullptr,result.c_str(),nullptr);
        return result;
    }
    return {};
}

static std::wstring downloads() {
    if(!downloadFolder.empty())return downloadFolder;
    return default_downloads();
}

static std::wstring app_file(const wchar_t *name) {
    wchar_t module[32768]{};
    DWORD length=GetModuleFileNameW(nullptr,module,32768);
    if(!length||length>=32768)return {};
    std::wstring path(module,length);
    size_t slash=path.find_last_of(L"\\/");
    if(slash==std::wstring::npos)return {};
    return path.substr(0,slash+1)+name;
}

static std::wstring aria2_executable() {
    std::wstring path=app_file(L"aria2c.exe");
    if(GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES)return path;
    path=app_file(L"aria2\\aria2c.exe");
    if(GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES)return path;
    return {};
}

static bool supported_aria_uri(const std::wstring& uri) {
    return uri.size()>7 &&
        (_wcsnicmp(uri.c_str(),L"http://",7)==0 ||
         _wcsnicmp(uri.c_str(),L"https://",8)==0 ||
         _wcsnicmp(uri.c_str(),L"ftp://",6)==0);
}

static bool start_aria2_for_download(
    const std::shared_ptr<Tab>& source,
    ICoreWebView2DownloadStartingEventArgs* args,
    const std::wstring& target) {
    if(aria2_executable().empty()||!source||!source->web)return false;
    ComPtr<ICoreWebView2DownloadOperation> operation;
    if(FAILED(args->get_DownloadOperation(&operation))||!operation)return false;
    LPWSTR uriRaw=nullptr;
    if(FAILED(operation->get_Uri(&uriRaw))||!uriRaw)return false;
    std::wstring uri=uriRaw;
    CoTaskMemFree(uriRaw);
    if(!supported_aria_uri(uri))return false;

    // Cancel WebView2's transfer now; the deferral lets aria2 receive the
    // current profile cookies before it queues the replacement transfer.
    ComPtr<ICoreWebView2Deferral> deferral;
    if(FAILED(args->GetDeferral(&deferral))||!deferral)return false;
    ComPtr<ICoreWebView2DownloadStartingEventArgs> keepArgs=args;
    args->put_Cancel(TRUE);
    args->put_Handled(TRUE);

    ComPtr<ICoreWebView2_2> web2;
    ComPtr<ICoreWebView2CookieManager> cookies;
    if(FAILED(source->web.As(&web2))||
       FAILED(web2->get_CookieManager(&cookies))||!cookies) {
        swvd::aria2_add(uri,target,L"");
        deferral->Complete();
        return true;
    }

    auto cookieCallback=Callback<ICoreWebView2GetCookiesCompletedHandler>(
            [deferral,keepArgs,uri,target](HRESULT hr,
                ICoreWebView2CookieList* list)->HRESULT {
                std::wstring header;
                UINT count=0;
                if(SUCCEEDED(hr)&&list&&SUCCEEDED(list->get_Count(&count))) {
                    for(UINT i=0;i<count;++i) {
                        ComPtr<ICoreWebView2Cookie> cookie;
                        if(FAILED(list->GetValueAtIndex(i,&cookie))||!cookie)continue;
                        LPWSTR name=nullptr,value=nullptr;
                        if(SUCCEEDED(cookie->get_Name(&name))&&name&&
                           SUCCEEDED(cookie->get_Value(&value))&&value) {
                            if(!header.empty())header+=L"; ";
                            header+=name; header+=L"="; header+=value;
                        }
                        CoTaskMemFree(name);
                        CoTaskMemFree(value);
                    }
                }
                swvd::aria2_add(uri,target,header);
                deferral->Complete();
                return S_OK;
            });
    if(FAILED(cookies->GetCookies(uri.c_str(),cookieCallback.Get()))) {
        swvd::aria2_add(uri,target,L"");
        deferral->Complete();
    }
    return true;
}

static std::wstring fixed_runtime_folder() {
    std::wstring path=app_file(L"WebView2Runtime");
    DWORD attributes=GetFileAttributesW(path.c_str());
    return attributes!=INVALID_FILE_ATTRIBUTES&&
           (attributes&FILE_ATTRIBUTE_DIRECTORY)?path:L"";
}

static ComPtr<ICoreWebView2Profile> get_profile(
    const std::shared_ptr<Tab> &tab
) {
    ComPtr<ICoreWebView2Profile> result;

    if(!tab||!tab->web)return result;

    ComPtr<ICoreWebView2_13> v13;

    if(SUCCEEDED(tab->web.As(&v13)))
        v13->get_Profile(&result);

    return result;
}

#include "filters.inc"
#include "browser_menu.inc"
#include "tab_events.inc"
static void apply_profile(const std::shared_ptr<Tab> &tab) {
    auto profile=get_profile(tab);

    if(!profile)return;
    sessionProfile=profile;
    profileDirty=false;

    COREWEBVIEW2_PREFERRED_COLOR_SCHEME scheme=
        theme==1?COREWEBVIEW2_PREFERRED_COLOR_SCHEME_LIGHT:
        theme==2?COREWEBVIEW2_PREFERRED_COLOR_SCHEME_DARK:
                 COREWEBVIEW2_PREFERRED_COLOR_SCHEME_AUTO;

    profile->put_PreferredColorScheme(scheme);

    std::wstring path=downloads();

    if(!path.empty())
        profile->put_DefaultDownloadFolderPath(path.c_str());

    // Use only the selected password manager.
    ComPtr<ICoreWebView2Profile6> profile6;

    if(SUCCEEDED(profile.As(&profile6))) {
        profile6->put_IsPasswordAutosaveEnabled(nativePasswords&&!swv_private());

        // Do not collect unrelated general form autofill data.
        profile6->put_IsGeneralAutofillEnabled(FALSE);
    }
}

static void update_source(const std::shared_ptr<Tab> &tab) {
    if(!tab||!tab->web)return;

    LPWSTR source=nullptr;

    if(SUCCEEDED(tab->web->get_Source(&source))&&source) {
        browser_tab_source(tab->id,source);
        if(!tab->closed) {
            std::wstring url=source;
            if(session_url(url))tab->lastURL=url;
            save_session();
        }
        CoTaskMemFree(source);
    }
}

static ULONGLONG sessionWriteAt=0;

static void save_session_now() {
    if(swv_private()||closing)return;

    std::wstring data;
    int count=0;

    for(auto& item:tabs) {
        auto& t=item.second;
        if(!t||t->closed)continue;

        std::wstring url;
        bool live=false;
        if(t->web) {
            LPWSTR raw=nullptr;
            if(SUCCEEDED(t->web->get_Source(&raw))&&raw) {
                url=raw;
                live=true;
                CoTaskMemFree(raw);
            }
        }
        if(!live) {
            if(!t->lastURL.empty())url=t->lastURL;
            else url=t->pending;
        }
        if(!session_url(url))continue;

        if(!data.empty())data+=L'\n';
        data+=url;
        if(++count>=32)break;
    }

    HKEY key=nullptr;
    if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Search WV",0,nullptr,0,
        KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS)return;

    if(data.empty())
        RegDeleteValueW(key,L"Session");
    else
        RegSetValueExW(key,L"Session",0,REG_SZ,(const BYTE*)data.c_str(),
            DWORD((data.size()+1)*sizeof(wchar_t)));

    RegCloseKey(key);
    sessionWriteAt=0;
}

static void save_session() {
    if(swv_private()||closing)return;
    ULONGLONG now=GetTickCount64();
    if(sessionWriteAt&&now<sessionWriteAt)return;
    sessionWriteAt=now+750;
}

static void flush_session_if_due() {
    if(!sessionWriteAt)return;
    if(GetTickCount64()<sessionWriteAt)return;
    save_session_now();
}

extern "C" int view_session_load(wchar_t *buffer,int capacity) {
    if(!buffer||capacity<=0)return 0;
    buffer[0]=0;

    DWORD bytes=DWORD(capacity)*sizeof(wchar_t);
    if(RegGetValueW(HKEY_CURRENT_USER,L"Software\\Search WV",L"Session",
        RRF_RT_REG_SZ,nullptr,buffer,&bytes)!=ERROR_SUCCESS) {
        buffer[0]=0;
        return 0;
    }

    buffer[capacity-1]=0;
    return int(wcslen(buffer));
}

extern "C" void view_zoom(int direction) {
    if(direction==0)zoomFactor=1.0;
    else if(direction>0)zoomFactor*=1.1;
    else zoomFactor/=1.1;

    if(zoomFactor<0.25)zoomFactor=0.25;
    if(zoomFactor>5.0)zoomFactor=5.0;

    if(!swv_private()) {
        DWORD percent=DWORD(zoomFactor*100.0+0.5);
        RegSetKeyValueW(HKEY_CURRENT_USER,L"Software\\Search WV",
            L"ZoomPercent",REG_DWORD,&percent,sizeof(percent));
    }

    for(auto& item:tabs) {
        auto& t=item.second;
        if(t&&t->controller)t->controller->put_ZoomFactor(zoomFactor);
    }
    if(spare)spare->put_ZoomFactor(zoomFactor);
}

extern "C" void view_find(const wchar_t *term,BOOL backwards,BOOL restart) {
    auto t=current();
    if(!t||!t->web||closing)return;

    if(!term||!*term) {
        if(t->find)t->find->Stop();
        if(!closing)PostMessageW(parent,SWV_FIND,0,-1);
        return;
    }

    ComPtr<ICoreWebView2_28> web28;
    if(FAILED(t->web.As(&web28))||!web28) {
        PostMessageW(parent,SWV_FIND,0,-1);
        return;
    }

    if(!t->find&&(FAILED(web28->get_Find(&t->find))||!t->find)) {
        PostMessageW(parent,SWV_FIND,0,-1);
        return;
    }

    if(!t->findWired) {
        t->findWired=true;
        t->find->add_MatchCountChanged(
            Callback<ICoreWebView2FindMatchCountChangedEventHandler>(
                [](ICoreWebView2Find* find,IUnknown*)->HRESULT {
                    if(closing)return S_OK;
                    INT32 count=0,index=-1;
                    find->get_MatchCount(&count);
                    find->get_ActiveMatchIndex(&index);
                    PostMessageW(parent,SWV_FIND,WPARAM(count),LPARAM(index));
                    return S_OK;
                }).Get(),&t->findCountToken);
        t->find->add_ActiveMatchIndexChanged(
            Callback<ICoreWebView2FindActiveMatchIndexChangedEventHandler>(
                [](ICoreWebView2Find* find,IUnknown*)->HRESULT {
                    if(closing)return S_OK;
                    INT32 count=0,index=-1;
                    find->get_MatchCount(&count);
                    find->get_ActiveMatchIndex(&index);
                    PostMessageW(parent,SWV_FIND,WPARAM(count),LPARAM(index));
                    return S_OK;
                }).Get(),&t->findActiveToken);
    }

    if(restart) {
        ComPtr<ICoreWebView2Environment15> env15;
        ComPtr<ICoreWebView2FindOptions> options;
        if(FAILED(env.As(&env15))||
           FAILED(env15->CreateFindOptions(&options))||!options) {
            PostMessageW(parent,SWV_FIND,0,-1);
            return;
        }
        options->put_FindTerm(term);
        options->put_IsCaseSensitive(FALSE);
        options->put_ShouldHighlightAllMatches(TRUE);
        options->put_ShouldMatchWord(FALSE);
        options->put_SuppressDefaultFindDialog(TRUE);
        std::weak_ptr<Tab> weak=t;
        HRESULT hr=t->find->Start(options.Get(),
            Callback<ICoreWebView2FindStartCompletedHandler>(
                [weak](HRESULT hr)->HRESULT {
                    auto tab=weak.lock();
                    if(!tab||closing)return S_OK;
                    if(FAILED(hr))PostMessageW(parent,SWV_FIND,0,-1);
                    else {
                        INT32 count=0,index=-1;
                        if(tab->find) {
                            tab->find->get_MatchCount(&count);
                            tab->find->get_ActiveMatchIndex(&index);
                        }
                        PostMessageW(parent,SWV_FIND,WPARAM(count),LPARAM(index));
                    }
                    return S_OK;
                }).Get());
        if(FAILED(hr))PostMessageW(parent,SWV_FIND,0,-1);
    }
    else if(backwards)t->find->FindPrevious();
    else t->find->FindNext();
}

static void update_title(const std::shared_ptr<Tab> &tab) {
    if(!tab||!tab->web)return;

    LPWSTR title=nullptr;

    if(SUCCEEDED(tab->web->get_DocumentTitle(&title))&&title) {
        browser_tab_title(tab->id,title);
        CoTaskMemFree(title);
    }
}

static ULONGLONG background_delay() {
    if(!swvAdaptive)return 0;
    if(swvGaming)return 2000;
    if(swvConserve)return 5000;
    return lowMemory ? 15000 : 30000;
}

static bool tab_playing_audio(const std::shared_ptr<Tab>& tab) {
    ComPtr<ICoreWebView2_8> guardAudio;
    BOOL playingNow=FALSE;
    if(FAILED(tab->web.As(&guardAudio))||
       FAILED(guardAudio->get_IsDocumentPlayingAudio(&playingNow))||
       playingNow)
        return true;
    return false;
}

static bool keep_recent_tab(const std::shared_ptr<Tab>& tab) {
    if(!keepCount||swvConserve)return false;
    DWORD newer=0;
    for(const auto& item:tabs){
        const auto& other=item.second;
        if(other->id!=active&&other->web&&other->lastUse>tab->lastUse)++newer;
    }
    return newer<keepCount;
}

static bool background_wait(const std::shared_ptr<Tab>& tab) {
    if(!swvAdaptive)return false;
    ULONGLONG now=GetTickCount64();
    if(!tab->perfHidden)tab->perfHidden=now;
    return now-tab->perfHidden<background_delay();
}

// Recycle closes the WebView2 controller without asking it to suspend.
// The URL is kept in pending so selecting the tab reloads it.
static bool park_tab(const std::shared_ptr<Tab> &tab) {
    if(!tab||!tab->web||tab->closed||tab->parked||tab->showing||
       tab->id==active||tab->starting||tab->suspending||
       tab->needsProfile||tab->popup||closing)
        return false;
    if(!tab->transfers.empty()||protected_now(tab))return false;

    std::wstring url=tab->lastURL;
    if(!library_ui::page(url)){
        LPWSTR source=nullptr;
        if(SUCCEEDED(tab->web->get_Source(&source))&&source){
            std::wstring candidate=source;
            CoTaskMemFree(source);
            if(library_ui::page(candidate))url=candidate;
        }
    }
    if(!library_ui::page(url))return false;
    if(tab_playing_audio(tab))return false;

    tab->pending=url;
    tab->lastURL=url;
    if(tab->find)tab->find->Stop();
    tab->find.Reset();
    tab->findWired=false;
    if(tab->controller)tab->controller->Close();
    tab->controller.Reset();
    tab->web.Reset();
    tab->sleeping=false;
    tab->suspending=false;
    tab->ready=false;
    tab->showing=false;
    tab->parked=true;
    tab->perfHidden=0;
    tab->perfRetry=0;
    return true;
}

static bool recycle_tab(const std::shared_ptr<Tab> &tab) {
    if(!tab||!tab->web||tab->closed||tab->parked||tab->showing||
       tab->id==active||tab->suspending||!tab->ready||
       tab->needsProfile||tab->popup||closing)
        return false;
    if(protected_now(tab)||background_wait(tab))return false;
    if(keep_recent_tab(tab))return false;
    return park_tab(tab);
}

static void suspend_tab(const std::shared_ptr<Tab> &tab) {

    if(idleMode!=1||!tab||!tab->web||tab->closed||
       tab->showing||tab->sleeping||
       tab->suspending||protected_now(tab)||
       tab->needsProfile||tab->popup||
       !tab->ready||closing)
        return;

    if(background_wait(tab))return;
    if(tab_playing_audio(tab))return;
    if(keep_recent_tab(tab))return;
    ComPtr<ICoreWebView2_3> v3;
    if(FAILED(tab->web.As(&v3)))return;
    std::weak_ptr<Tab> weak=tab;
    tab->suspending=true;
    HRESULT hr=v3->TrySuspend(
        Callback<ICoreWebView2TrySuspendCompletedHandler>(
            [weak](HRESULT hr,BOOL ok)->HRESULT {
                auto t=weak.lock();
                if(!t||t->closed||closing)return S_OK;
                t->suspending=false;
                t->sleeping=SUCCEEDED(hr)&&ok&&!t->showing;
                if(t && t->showing && t->web) {
                    ComPtr<ICoreWebView2_3> resumed;

                    if(SUCCEEDED(t->web.As(&resumed)))
                        resumed->Resume();
                }

                return S_OK;
            }).Get());
    if(FAILED(hr))tab->suspending=false;
}

static bool windowActive=true;
static BOOL lastVisible=FALSE;
static BOOL boundsDirty=FALSE;
static void memory_target(const std::shared_ptr<Tab>& t,bool show) {
    if(!t||!t->web||closing)return;
    ComPtr<ICoreWebView2_19> control;
    if(t->web && SUCCEEDED(t->web.As(&control)))
        control->put_MemoryUsageTargetLevel(((show&&windowActive)||(!lowMemory&&!swvConserve)) ?
            COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_NORMAL :
            COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW);
}

extern "C" void view_activation(BOOL value) {
    windowActive=value!=FALSE;
    auto t=current();
    if(t&&t->showing)memory_target(t,true);
}

static void refresh_visibility() {
    for(auto &entry:tabs) {
        auto t=entry.second;

        if(!t->controller)continue;

        bool show=!closing && visible &&
            t->id==active;

        if(show==t->showing)continue;

        t->perfHidden=show?0:GetTickCount64();
        t->perfRetry=0;
        if(!show)memory_target(t,false);
        if(show) {
            t->lastUse=++tick;
            t->sleeping=false;
            t->controller->put_Bounds(bounds);
            t->controller->put_IsVisible(TRUE);

            if(!t->showing && t->web) {
                ComPtr<ICoreWebView2_3> v3;

                if(SUCCEEDED(t->web.As(&v3)))
                    v3->Resume();
            }

            t->showing=true;
            memory_target(t,true);
        } else if(t->showing) {
            t->controller->put_IsVisible(FALSE);
            t->showing=false;

            if(idleMode==2)recycle_tab(t);
            else suspend_tab(t);
        }
    }
}

static void register_downloads(const std::shared_ptr<Tab> &tab) {
    ComPtr<ICoreWebView2_4> v4;

    if(FAILED(tab->web.As(&v4)))return;

    EventRegistrationToken token={};

    v4->add_DownloadStarting(
        Callback<ICoreWebView2DownloadStartingEventHandler>(
            [owner=tab->id](ICoreWebView2*,ICoreWebView2DownloadStartingEventArgs *args)
                ->HRESULT {

                auto source=find_tab(owner);

                LPWSTR original=nullptr;

                if(FAILED(args->get_ResultFilePath(&original))||!original) {
                    args->put_Cancel(TRUE);
                    return S_OK;
                }

                std::wstring name=original;
                CoTaskMemFree(original);

                size_t slash=name.find_last_of(L"\\/");

                if(slash!=std::wstring::npos)
                    name=name.substr(slash+1);

                std::wstring dir=downloads();

                if(dir.empty()||name.empty()||name==L"."||name==L"..") {
                    args->put_Cancel(TRUE);
                    return S_OK;
                }

                SHCreateDirectoryExW(nullptr,dir.c_str(),nullptr);

                std::wstring target=dir+L"\\"+name;

                size_t dot=name.find_last_of(L'.');

                std::wstring stem=dot==std::wstring::npos
                    ?name:name.substr(0,dot);

                std::wstring ext=dot==std::wstring::npos
                    ?L"":name.substr(dot);

                for(int i=1;
                    GetFileAttributesW(target.c_str())!=INVALID_FILE_ATTRIBUTES;
                    ++i) {

                    target=dir+L"\\"+stem+
                        L" ("+std::to_wstring(i)+L")"+ext;
                }

                if(!aria2_executable().empty()&&
                   start_aria2_for_download(source,args,target)) {
                    args->put_Cancel(TRUE);
                    args->put_Handled(TRUE);
                    return S_OK;
                }

                if(FAILED(args->put_ResultFilePath(target.c_str()))) {
                    args->put_Cancel(TRUE);
                    return S_OK;
                }

                ComPtr<ICoreWebView2DownloadOperation> op;
                if(source&&SUCCEEDED(args->get_DownloadOperation(&op))&&op) {
                    source->transfers.push_back(op);
                    swvd::track_web(op.Get());
                }
                args->put_Handled(TRUE);

                return S_OK;
            }).Get(),&token);
}

static void start_tab(const std::shared_ptr<Tab> &tab);

static void complete_popup(
    const std::shared_ptr<Tab> &tab,bool success
) {
    if(tab->popup) {
        if(success && tab->web) {
            if(FAILED(tab->popup->put_NewWindow(tab->web.Get())))
                tab->popup->put_Handled(TRUE);
        } else {
            tab->popup->put_Handled(TRUE);
        }

        if(tab->deferral)tab->deferral->Complete();

        tab->popup.Reset();
        tab->deferral.Reset();
    }
}

static void setup_context_menu(const std::shared_ptr<Tab> &tab) {
    if(!tab||!tab->web)return;
    ComPtr<ICoreWebView2_15> web15;
    if(FAILED(tab->web.As(&web15))||!web15)return;

    EventRegistrationToken token{};
    web15->add_ContextMenuRequested(
        Callback<ICoreWebView2ContextMenuRequestedEventHandler>(
            [](ICoreWebView2*,ICoreWebView2ContextMenuRequestedEventArgs* args)->HRESULT {
                if(!args||closing)return S_OK;
                ComPtr<ICoreWebView2ContextMenuTarget> target;
                BOOL hasLink=FALSE;
                if(FAILED(args->get_ContextMenuTarget(&target))||!target||
                   FAILED(target->get_HasLinkUri(&hasLink))||!hasLink)
                    return S_OK;
                LPWSTR raw=nullptr;
                std::wstring uri;
                if(SUCCEEDED(target->get_LinkUri(&raw))&&raw) {
                    uri=raw;
                    CoTaskMemFree(raw);
                }
                if(uri.empty()||uri.size()>8191)return S_OK;

                ComPtr<ICoreWebView2ContextMenuItemCollection> items;
                ComPtr<ICoreWebView2Environment9> env9;
                if(FAILED(args->get_MenuItems(&items))||!items)return S_OK;
                if(FAILED(env.As(&env9))||!env9)return S_OK;

                auto insert=[&](const wchar_t *label,UINT32 index,auto handler) {
                    ComPtr<ICoreWebView2ContextMenuItem> item;
                    if(FAILED(env9->CreateContextMenuItem(label,nullptr,
                        COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND_COMMAND,&item))||!item)
                        return;
                    EventRegistrationToken selected{};
                    item->add_CustomItemSelected(
                        Callback<ICoreWebView2CustomItemSelectedEventHandler>(handler).Get(),
                        &selected);
                    items->InsertValueAtIndex(index,item.Get());
                };

                insert(L"Open link in new tab",0,[uri](ICoreWebView2ContextMenuItem*,IUnknown*)->HRESULT {
                    size_t bytes=(uri.size()+1)*sizeof(wchar_t);
                    auto *copy=(wchar_t*)CoTaskMemAlloc(bytes);
                    if(!copy)return S_OK;
                    memcpy(copy,uri.c_str(),bytes);
                    if(!PostMessageW(parent,SWV_OPEN,0,(LPARAM)copy))
                        CoTaskMemFree(copy);
                    return S_OK;
                });
                insert(L"Copy link address",1,[uri](ICoreWebView2ContextMenuItem*,IUnknown*)->HRESULT {
                    if(OpenClipboard(parent)) {
                        EmptyClipboard();
                        SIZE_T bytes=(uri.size()+1)*sizeof(wchar_t);
                        HGLOBAL memory=GlobalAlloc(GMEM_MOVEABLE,bytes);
                        if(memory) {
                            void *data=GlobalLock(memory);
                            if(data) {
                                memcpy(data,uri.c_str(),bytes);
                                GlobalUnlock(memory);
                                if(!SetClipboardData(CF_UNICODETEXT,memory))
                                    GlobalFree(memory);
                            }
                            else GlobalFree(memory);
                        }
                        CloseClipboard();
                    }
                    return S_OK;
                });
                return S_OK;
            }).Get(),&token);
}

static void setup_events(const std::shared_ptr<Tab> &tab) {
    filters::attach(tab->web.Get());
    setup_context_menu(tab);
    extra_events(tab);
    int id=tab->id;
    EventRegistrationToken token={};

    ComPtr<ICoreWebView2_8> audio;
    if(SUCCEEDED(tab->web.As(&audio))) {
        audio->add_IsDocumentPlayingAudioChanged(
            Callback<ICoreWebView2IsDocumentPlayingAudioChangedEventHandler>(
                [id](ICoreWebView2*,IUnknown*)->HRESULT {
                    auto t=find_tab(id);
                    if(t&&!t->showing)suspend_tab(t);
                    return S_OK;
                }).Get(),&token);
    }

    tab->web->add_NavigationStarting(
        Callback<ICoreWebView2NavigationStartingEventHandler>(
            [id](ICoreWebView2* web,ICoreWebView2NavigationStartingEventArgs* args)->HRESULT {
                auto t=find_tab(id);
                if(t&&t->web.Get()==web) {
                    args->get_NavigationId(&t->navId);
                    browser_indicator(id,TRUE);++t->iconSerial;
                    browser_icon(id,nullptr);
                    t->ready=t->sleeping=false;
                }
                return S_OK;
            }).Get(),&token);
    // A tab may finish starting after the user has already switched away.
    tab->web->add_NavigationCompleted(
        Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [id](ICoreWebView2* web,ICoreWebView2NavigationCompletedEventArgs* args)->HRESULT {
                auto t=find_tab(id);
                if(!t||t->web.Get()!=web||closing)return S_OK;
                UINT64 nav=0;args->get_NavigationId(&nav);
                if(nav&&t->navId&&nav!=t->navId)return S_OK;
                browser_indicator(id,FALSE);
                BOOL success=FALSE;
                t->ready=SUCCEEDED(args->get_IsSuccess(&success))&&success;
                if(t->ready){
                    auto entry=library_ui::read(t);
                    t->lastURL=entry.url;
                    library_ui::record(library_ui::history,entry,200);
                    save_session();
                    reader_apply_preference(t);
                }
                if(!t->showing)suspend_tab(t);
                return S_OK;
            }).Get(),&token);

    tab->web->add_SourceChanged(
        Callback<ICoreWebView2SourceChangedEventHandler>(
            [id](ICoreWebView2*,ICoreWebView2SourceChangedEventArgs*)
                ->HRESULT {

                update_source(find_tab(id));
                return S_OK;
            }).Get(),&token);

    tab->web->add_DocumentTitleChanged(
        Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
            [id](ICoreWebView2*,IUnknown*)->HRESULT {
                update_title(find_tab(id));
                return S_OK;
            }).Get(),&token);

    tab->web->add_WindowCloseRequested(
        Callback<ICoreWebView2WindowCloseRequestedEventHandler>(
            [id](ICoreWebView2*,IUnknown*)->HRESULT {
                PostMessageW(parent,SWV_TAB_CLOSED,id,0);
                return S_OK;
            }).Get(),&token);

    tab->web->add_NewWindowRequested(
        Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [id](ICoreWebView2*,ICoreWebView2NewWindowRequestedEventArgs *args)
                ->HRESULT {

                if(closing) {
                    args->put_Handled(TRUE);
                    return S_OK;
                }

                ComPtr<ICoreWebView2Deferral> deferral;

                if(FAILED(args->GetDeferral(&deferral))) {
                    args->put_Handled(TRUE);
                    return S_OK;
                }

                int newId=browser_popup();

                if(!newId) {
                    args->put_Handled(TRUE);
                    deferral->Complete();
                    return S_OK;
                }

                auto t=std::make_shared<Tab>();

                auto opener=find_tab(id);
                if(opener)t->opener=id;
                t->id=newId;
                t->popup=args;
                t->deferral=deferral;

                tabs[newId]=t;
                active=newId;

                start_tab(t);
                refresh_visibility();

                return S_OK;
            }).Get(),&token);

    tab->controller->add_AcceleratorKeyPressed(
        Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
            [](ICoreWebView2Controller*,
               ICoreWebView2AcceleratorKeyPressedEventArgs *args)
                ->HRESULT {

                COREWEBVIEW2_KEY_EVENT_KIND kind;
                UINT key=0;

                args->get_KeyEventKind(&kind);
                args->get_VirtualKey(&key);

                if(kind!=COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN &&
                   kind!=COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN)
                    return S_OK;

                bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)!=0;
                bool alt=(GetKeyState(VK_MENU)&0x8000)!=0;
                bool shift=(GetKeyState(VK_SHIFT)&0x8000)!=0;

                int action=A_NONE;

                if(key==VK_F11)action=A_FULL;
                else if(key==VK_ESCAPE){PostMessageW(parent,SWV_ACTION,A_STOP,0);return S_OK;}
                else if(ctrl&&key=='F')action=A_FIND;
                else if(ctrl&&shift&&key=='R')action=A_READER;
                else if(ctrl&&shift&&key=='A')action=A_TAB_SWITCHER;
                else if(ctrl&&(key==VK_OEM_PLUS||key==VK_ADD||key=='='))action=A_ZOOM_IN;
                else if(ctrl&&(key==VK_OEM_MINUS||key==VK_SUBTRACT||key=='-'))action=A_ZOOM_OUT;
                else if(ctrl&&(key=='0'||key==VK_NUMPAD0))action=A_ZOOM_RESET;
                else if(ctrl&&key=='N')action=shift?A_PRIVATE:A_WINDOW;
                else if(ctrl&&key=='H')action=A_HISTORY;
                else if(ctrl&&key=='J')action=A_DOWNLOAD;
                else if(ctrl&&key=='D')action=A_BOOKMARK;
                else if(ctrl&&shift&&key=='B')action=A_BOOKS;
                else if(ctrl&&key=='T')action=shift?A_REOPEN:A_NEW_TAB;
                else if(ctrl&&key=='W')action=A_CLOSE_TAB;
                else if(ctrl&&key==VK_TAB)
                    action=shift?A_PREV_TAB:A_NEXT_TAB;

                else if(ctrl&&key=='L')action=A_FOCUS;
                else if(ctrl&&key==VK_OEM_COMMA)action=A_SETTINGS;
                else if(key==VK_F5)action=A_RELOAD;
                else if(alt&&key==VK_LEFT)action=A_BACK;
                else if(alt&&key==VK_RIGHT)action=A_FORWARD;

                if(action!=A_NONE) {
                    args->put_Handled(TRUE);
                    PostMessageW(parent,SWV_ACTION,action,0);
                }

                return S_OK;
            }).Get(),&token);

    register_downloads(tab);
}

static void start_tab(const std::shared_ptr<Tab> &tab) {
    if(!env||!tab||tab->parked||tab->controller||tab->starting||tab->closed||closing||
       (!tab->popup&&!tab->needsProfile&&tab->pending==L"about:blank"))
        return;

    tab->starting=true;

    auto attach=
            [tab](HRESULT hr,ICoreWebView2Controller *created)->HRESULT {

                tab->starting=false;
                if(tab->closed||closing) {
                    if(tab->needsProfile && pendingClearKind) {
                        int kind=pendingClearKind;
                        pendingClearKind=0;
                        tab->needsProfile=false;
                        PostMessageW(parent,SWV_DATA_DONE,kind,0);
                    }
                    if(created)created->Close();

                    complete_popup(tab,false);
                    return S_OK;
                }

                if(FAILED(hr)||!created) {
                    if(tab->needsProfile && pendingClearKind) {
                        int kind=pendingClearKind;
                        pendingClearKind=0;
                        tab->needsProfile=false;
                        PostMessageW(parent,SWV_DATA_DONE,kind,0);
                    }
                    PostMessageW(parent,SWV_ERROR,0,0);
                    complete_popup(tab,false);
                    browser_tab_title(tab->id,L"Unable to load tab");
                    return S_OK;
                }

                tab->controller=created;
                created->put_ZoomFactor(zoomFactor);

                if(FAILED(created->get_CoreWebView2(&tab->web))||!tab->web) {
                    complete_popup(tab,false);

                    created->Close();
                    tab->controller.Reset();

                    browser_tab_title(tab->id,L"Unable to load tab");
                    return S_OK;
                }

                if(!visible||tab->id!=active)created->put_Bounds(bounds);
                created->put_IsVisible(FALSE);
                tab->showing=false;

                if(!swv_private()&&!nativePasswords)swv_login::attach(tab->web.Get(),parent);
                ComPtr<ICoreWebView2Settings> cfg;
                ComPtr<ICoreWebView2Settings4> passwords;
                if(SUCCEEDED(tab->web->get_Settings(&cfg))&&cfg&&SUCCEEDED(cfg.As(&passwords))){
                    passwords->put_IsPasswordAutosaveEnabled(nativePasswords&&!swv_private());
                    passwords->put_IsGeneralAutofillEnabled(FALSE);
                }
                swvd_attach(tab->web.Get());
                setup_events(tab);
                if(profileDirty)apply_profile(tab);

                // Authentication popups retain their opener relationship.
                if(tab->popup)
                    complete_popup(tab,true);
                else
                    tab->web->Navigate(tab->pending.c_str());
                std::wstring().swap(tab->pending);

                refresh_visibility();
                if(!tab->showing)memory_target(tab,false);
                if(tab->showing && tab->focusFrom && GetFocus()==tab->focusFrom &&
                   GetForegroundWindow()==parent)view_focus();
                tab->focusFrom=nullptr;
                if(tab->needsProfile) {
                    tab->needsProfile=false;
                    if(IsWindow(tab->list) && IsWindow(tab->status))
                        view_list_sites(tab->list,tab->status);
                    else if(pendingClearKind) {
                        int kind=pendingClearKind;
                        pendingClearKind=0;
                        view_clear_saved_data(kind,nullptr,nullptr);
                    }
                }
                tab->needsProfile=false;
                return S_OK;
            };
    if(spare&&!tab->popup) {
        auto cached=spare;
        spare.Reset();
        cached->put_ZoomFactor(zoomFactor);
        attach(S_OK,cached.Get());
        return;
    }
    auto callback=Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(std::move(attach));
    HRESULT result=E_FAIL;
    if(swv_private()){
        ComPtr<ICoreWebView2Environment10> api;
        ComPtr<ICoreWebView2ControllerOptions> opt;
        if(SUCCEEDED(env.As(&api))&&SUCCEEDED(api->CreateCoreWebView2ControllerOptions(&opt))&&
           SUCCEEDED(opt->put_IsInPrivateModeEnabled(TRUE)))
            result=api->CreateCoreWebView2ControllerWithOptions(parent,opt.Get(),callback.Get());
    }else result=env->CreateCoreWebView2Controller(parent,callback.Get());
    if(FAILED(result)) {
        PostMessageW(parent,SWV_ERROR,0,0);
        complete_popup(tab,false);

        tab->starting=false;
        browser_tab_title(tab->id,L"Unable to create tab");
    }
}

// Native tabs have no WebView, browser process, or session directory.
static bool request_engine(const std::shared_ptr<Tab>& tab,bool warm=false) {
    if(!tab||closing||tab->closed)return false;
    if(!warm&&!tab->needsProfile && tab->pending==L"about:blank")return true;
    if(env) { start_tab(tab); return true; }
    if(booting)return true;
    if(session.empty())session=make_session();
    if(session.empty())return false;
    if(profileFolder.empty())profileFolder=swv_private()?session+L"\\PrivateProfile":make_profile();
    if(session.empty()||profileFolder.empty())return false;
    ComPtr<ICoreWebView2EnvironmentOptions> options;
    BOOL swvAnimations=TRUE;
    SystemParametersInfoW(
        SPI_GETCLIENTAREAANIMATION,
        0,
        &swvAnimations,
        0
    );

    std::wstring swvSwitches=switches;

    if(!swvSwitches.empty())
        swvSwitches+=L" ";

    swvSwitches+=
        ((swv_mode_flags()&4)&&swvAnimations)
        ?L"--enable-smooth-scrolling"
        :L"--disable-smooth-scrolling";

    if(!swvSwitches.empty()) {
        auto flags=Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
        if(!flags||FAILED(flags->put_AdditionalBrowserArguments(swvSwitches.c_str()))||
            FAILED(flags.As(&options)))return false;
    }
    booting=true;
    std::wstring fixedRuntime=fixed_runtime_folder();
    // Permanent user data folder. Never delete it during session cleanup.
    HRESULT result=CreateCoreWebView2EnvironmentWithOptions(
        fixedRuntime.empty()?nullptr:fixedRuntime.c_str(),
        profileFolder.c_str(),options.Get(),

        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [warm](HRESULT hr,ICoreWebView2Environment *created)->HRESULT {

                booting=false;
                if(closing)return S_OK;
                if(FAILED(hr)||!created) {
                    PostMessageW(parent,SWV_ERROR,0,0);
                    return S_OK;
                }

                env=created;
                if(!swv_private())SetPropW(parent,L"SearchWV.Normal.Active",(HANDLE)1);

                bool busy=false;
                for(auto &entry:tabs) {
                    start_tab(entry.second);
                    busy=busy||entry.second->starting||entry.second->controller;
                }
                // Warm at most one unused controller. Drop it if a real request won the race.
                if(!swv_private()&&warm&&startup==2&&!busy&&!swvConserve) {
                    env->CreateCoreWebView2Controller(parent,
                        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                            [](HRESULT hr,ICoreWebView2Controller* ctrl)->HRESULT {
                                if(!ctrl)return S_OK;
                                bool used=closing||swvConserve||FAILED(hr);
                                for(auto& e:tabs)if(e.second->starting||e.second->controller)used=true;
                                if(used||FAILED(ctrl->put_IsVisible(FALSE)))ctrl->Close();
                                else spare=ctrl;
                                return S_OK;
                            }).Get());
                }

                return S_OK;
            }).Get());

    if(FAILED(result))booting=false;
    return SUCCEEDED(result);
}

extern "C" BOOL view_create(HWND hwnd,const wchar_t *home) {
    parent=hwnd;
    DWORD filter=0,bytes=sizeof(filter);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Search WV",L"BlockAds",RRF_RT_REG_DWORD,nullptr,&filter,&bytes);
    filters::enabled=filter!=0;
    quick::load();
    if(!swv_private()){
        DWORD value=0,size=sizeof(value);
        RegGetValueW(HKEY_CURRENT_USER,L"Software\\Search WV",L"NativePasswords",RRF_RT_REG_DWORD,nullptr,&value,&size);
        nativePasswords=value==1;
    }
    closing=false;
    finished=false;
    DWORD zoomPercent=100,zoomBytes=sizeof(zoomPercent);
    if(RegGetValueW(HKEY_CURRENT_USER,L"Software\\Search WV",L"ZoomPercent",
        RRF_RT_REG_DWORD,nullptr,&zoomPercent,&zoomBytes)==ERROR_SUCCESS&&
       zoomPercent>=25&&zoomPercent<=500)
        zoomFactor=double(zoomPercent)/100.0;
    else
        zoomFactor=1.0;
    auto first=std::make_shared<Tab>();
    first->id=1;
    first->pending=home?home:L"about:blank";
    tabs[1]=first;
    active=1;
    return request_engine(first,startup!=0&&!swvConserve);
}

extern "C" void view_new_tab(int id,const wchar_t *url) {
    if(closing)return;

    auto t=std::make_shared<Tab>();

    t->id=id;
    t->pending=url?url:L"about:blank";

    tabs[id]=t;
    active=id;

    save_session();
    if(!request_engine(t))PostMessageW(parent,SWV_ERROR,0,0);
    refresh_visibility();
}

extern "C" void view_select_tab(int id) {
    active=id;

    refresh_visibility();
    auto t=current();
    if(t&&t->parked) {
        t->parked=false;
        if(!request_engine(t))PostMessageW(parent,SWV_ERROR,0,0);
    }
    if(t&&!t->web && t->pending!=L"about:blank")browser_source(t->pending.c_str());
    else update_source(t);
}

static void release_tab(const std::shared_ptr<Tab> &tab) {
    if(!tab)return;

    tab->closed=true;
    complete_popup(tab,false);

    if(tab->find) {
        tab->find->Stop();
        tab->find.Reset();
        tab->findWired=false;
    }
    if(tab->controller)tab->controller->Close();

    tab->web.Reset();
    tab->controller.Reset();
}

#include "recover.inc"
extern "C" void view_close_tab(int id) {
    auto i=tabs.find(id);

    if(i==tabs.end())return;

    release_tab(i->second);
    tabs.erase(i);
    save_session();
}

extern "C" void view_resize(RECT r) {
    if(EqualRect(&r,&bounds)){boundsDirty=FALSE;return;}
    bounds=r;
    boundsDirty=TRUE;

    auto t=current();

    if(t&&t->showing&&t->controller&&r.right>r.left&&r.bottom>r.top)
        t->controller->put_Bounds(r);
}

extern "C" void view_visible(BOOL value) {
    if(value==visible&&lastVisible==value)return;
    visible=value;
    lastVisible=value;
    refresh_visibility();
}

extern "C" void view_navigate(const wchar_t *url) {
    auto t=current();

    if(!t||!url||closing)return;

    if(t->web) {
        t->web->Navigate(url);
        return;
    }
    t->pending=url;
    if(!request_engine(t))PostMessageW(parent,SWV_ERROR,0,0);
}

extern "C" void view_back(void) {
    auto t=current();

    if(!t||!t->web)return;

    BOOL enabled=FALSE;

    t->web->get_CanGoBack(&enabled);

    if(enabled)t->web->GoBack();
}

extern "C" void view_forward(void) {
    auto t=current();

    if(!t||!t->web)return;

    BOOL enabled=FALSE;

    t->web->get_CanGoForward(&enabled);

    if(enabled)t->web->GoForward();
}

extern "C" void view_reload(void) {
    auto t=current();

    if(t&&t->web)t->web->Reload();
    else if(t&&!request_engine(t))PostMessageW(parent,SWV_ERROR,0,0);
}

extern "C" void view_focus(void) {
    auto t=current();

    if(t&&!t->controller&&visible)t->focusFrom=GetFocus();
    if(t&&t->controller&&visible&&t->showing)
        t->controller->MoveFocus(
            COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

extern "C" void view_preferences(int value,const wchar_t *folder) {
    theme=value;
    downloadFolder=folder?folder:L"";

    // Every controller uses the same default profile.
    for(auto &entry:tabs) {
        if(entry.second->web){apply_profile(entry.second);return;}
    }
    // Reapply the new preferences on the next controller.
    profileDirty=true;
}

extern "C" void view_downloads(void) {
    std::wstring dir=downloads();

    if(dir.empty()){swvp_dialog(parent,L"Could not locate the Downloads folder.",L"Search WV",MB_ICONINFORMATION);return;}
    if(!dir.empty()) {
        SHCreateDirectoryExW(nullptr,dir.c_str(),nullptr);

        ShellExecuteW(parent,L"open",dir.c_str(),
            nullptr,nullptr,SW_SHOWNORMAL);
    }
}

extern "C" BOOL view_choose_folder(
    HWND owner,wchar_t *result,DWORD length
) {
    ComPtr<IFileDialog> dialog;

    if(FAILED(CoCreateInstance(
        CLSID_FileOpenDialog,nullptr,
        CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog))))
        return FALSE;

    DWORD options=0;
    dialog->GetOptions(&options);

    dialog->SetOptions(options|
        FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST);

    dialog->SetTitle(L"Choose download folder");

    if(FAILED(dialog->Show(owner)))return FALSE;

    ComPtr<IShellItem> item;

    if(FAILED(dialog->GetResult(&item)))return FALSE;

    PWSTR name=nullptr;

    if(FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&name)))
        return FALSE;

    BOOL ok=wcslen(name)<length;

    if(ok)wcscpy_s(result,length,name);

    CoTaskMemFree(name);

    return ok;
}

#include "cleanup.inc"
extern "C" void view_finish_close(void) {
    if(finished)return;

    flush_session_if_due();
    if(sessionWriteAt&&swv_private()==false)save_session_now();
    finished=true;

    KillTimer(parent,SWV_CLOSE_TIMER);

    for(auto &entry:tabs)
        release_tab(entry.second);

    tabs.clear();
    if(spare)spare->Close();
    spare.Reset();
    sessionProfile.Reset();
    env.Reset();

    if(sessionLock!=INVALID_HANDLE_VALUE) {
        CloseHandle(sessionLock);
        sessionLock=INVALID_HANDLE_VALUE;
    }

    // Only temporary session files are removed here.
    view_maintenance();
}

extern "C" void view_close(void) {
    if(closing)return;

    closing=true;

    // Browsing data is no longer cleared automatically on exit. Cache,
    // browsing history and download history are cleared from Settings > Privacy & data.
    for(auto &entry:tabs) {
        auto t=entry.second;
        if(t->controller)t->controller->put_IsVisible(FALSE);
    }

    RemovePropW(parent,L"SearchWV.Normal.Active");
    view_finish_close();
}
static std::shared_ptr<Tab> ready_tab() {
    auto t=current();

    if(t&&t->web)return t;

    for(auto &entry:tabs)
        if(entry.second->web)return entry.second;

    return nullptr;
}

static ComPtr<ICoreWebView2CookieManager> cookie_manager() {
    ComPtr<ICoreWebView2CookieManager> result;

    auto tab=ready_tab();

    if(!tab)return result;

    ComPtr<ICoreWebView2_2> v2;

    if(SUCCEEDED(tab->web.As(&v2)))
        v2->get_CookieManager(&result);

    return result;
}

static void status_text(HWND status,const wchar_t *text) {
    if(status&&IsWindow(status))
        SetWindowTextW(status,text);
}

extern "C" void view_list_sites(HWND list,HWND status) {
    auto cookies=cookie_manager();

    if(!cookies) {
        auto t=current();
        if(!t||closing)return;
        if(t->web){status_text(status,L"Cookie access unavailable.");return;}
        t->needsProfile=true;
        t->list=list;
        t->status=status;
        status_text(status,request_engine(t) ? L"Loading website data..." :
            L"Could not start WebView2. Click Refresh to retry.");
        return;
    }

    status_text(status,L"Reading saved website domains...");

    HRESULT result=cookies->GetCookies(
        L"",

        Callback<ICoreWebView2GetCookiesCompletedHandler>(
            [list,status](HRESULT hr,ICoreWebView2CookieList *items)->HRESULT {

                if(!IsWindow(list))return S_OK;

                if(FAILED(hr)||!items) {
                    status_text(status,L"Unable to list website data.");
                    return S_OK;
                }

                std::set<std::wstring> domains;
                UINT count=0;

                items->get_Count(&count);

                for(UINT i=0;i<count;++i) {
                    ComPtr<ICoreWebView2Cookie> cookie;

                    if(FAILED(items->GetValueAtIndex(i,&cookie)))
                        continue;

                    LPWSTR domain=nullptr;

                    if(SUCCEEDED(cookie->get_Domain(&domain))&&domain) {
                        domains.insert(domain);
                        CoTaskMemFree(domain);
                    }
                }

                SendMessageW(list,LB_RESETCONTENT,0,0);

                for(const auto &domain:domains)
                    SendMessageW(list,LB_ADDSTRING,0,
                        (LPARAM)domain.c_str());

                status_text(status,domains.empty()
                    ? L"No saved website cookies."
                    : L"Website domains refreshed.");

                return S_OK;
            }).Get());

    if(FAILED(result))
        status_text(status,L"Unable to load website domains.");
}

extern "C" void view_forget_site(
    const wchar_t *domain,HWND list,HWND status
) {
    auto cookies=cookie_manager();

    if(!cookies)return;

    std::wstring selected=domain;

    cookies->GetCookies(L"",
        Callback<ICoreWebView2GetCookiesCompletedHandler>(
            [cookies,selected,list,status](
                HRESULT hr,ICoreWebView2CookieList *items
            )->HRESULT {

                if(FAILED(hr)||!items)return S_OK;

                UINT count=0;
                items->get_Count(&count);

                for(UINT i=0;i<count;++i) {
                    ComPtr<ICoreWebView2Cookie> cookie;

                    if(FAILED(items->GetValueAtIndex(i,&cookie)))
                        continue;

                    LPWSTR domain=nullptr;

                    if(SUCCEEDED(cookie->get_Domain(&domain))&&domain) {
                        if(selected==domain)
                            cookies->DeleteCookie(cookie.Get());

                        CoTaskMemFree(domain);
                    }
                }

                if(IsWindow(list))
                    view_list_sites(list,status);

                return S_OK;
            }).Get());
}

extern "C" void view_clear_saved_data(
    int kind,HWND list,HWND status
) {
    auto tab=ready_tab();
    auto profile=sessionProfile?sessionProfile:get_profile(tab);
    if(!profile) {
        auto activeTab=current();
        if(activeTab && !closing && !list) {
            // The profile is only reachable through a WebView2 controller.
            // Start the environment on demand and finish the clear on attach.
            activeTab->list=nullptr;
            activeTab->status=nullptr;
            activeTab->needsProfile=true;
            pendingClearKind=kind;
            if(!request_engine(activeTab)) {
                activeTab->needsProfile=false;
                pendingClearKind=0;
                PostMessageW(parent,SWV_DATA_DONE,kind,0);
            }
            return;
        }
        if(list) status_text(status,L"Click Refresh to load the profile, then try again.");
        else PostMessageW(parent,SWV_DATA_DONE,kind,0);
        return;
    }

    ComPtr<ICoreWebView2Profile2> v2;

    if(FAILED(profile.As(&v2))) {
        if(list) status_text(status,L"This runtime does not support data management.");
        else PostMessageW(parent,SWV_DATA_DONE,kind,0);
        return;
    }

    COREWEBVIEW2_BROWSING_DATA_KINDS flags=
        kind==SWV_CLEAR_PASSWORDS
        ? COREWEBVIEW2_BROWSING_DATA_KINDS_PASSWORD_AUTOSAVE
        : kind==SWV_CLEAR_CACHE
        ? COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE
        : kind==SWV_CLEAR_HISTORY
        ? COREWEBVIEW2_BROWSING_DATA_KINDS_BROWSING_HISTORY
        : kind==SWV_CLEAR_DOWNLOAD_HISTORY
        ? COREWEBVIEW2_BROWSING_DATA_KINDS_DOWNLOAD_HISTORY
        : COREWEBVIEW2_BROWSING_DATA_KINDS_ALL_SITE;

    if(list) status_text(status,L"Clearing selected data...");

    HRESULT result=v2->ClearBrowsingData(flags,

        Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>(
            [kind,list,status](HRESULT hr)->HRESULT {

                BOOL ok=SUCCEEDED(hr);
                if(list) status_text(status,ok?
                    L"Selected data cleared.":
                    L"Unable to clear selected data.");

                if(kind==SWV_CLEAR_SITES && ok && IsWindow(list))
                    view_list_sites(list,status);

                if(!list)
                    PostMessageW(parent,SWV_DATA_DONE,kind,ok?1:0);

                return S_OK;
            }).Get());

    if(FAILED(result)) {
        if(list) status_text(status,L"Unable to begin data cleanup.");
        else PostMessageW(parent,SWV_DATA_DONE,kind,0);
    }
}


// SWV_LOGIN_SUGGESTIONS_V3
namespace swv_login {

static bool active(
    ICoreWebView2* web,
    HWND host,
    bool checkPointer
) {
    auto tab = current();

    if (
        !tab ||
        !tab->web ||
        tab->web.Get() != web ||
        !tab->controller ||
        !IsWindow(host)
    ) return false;

    HWND foreground = GetForegroundWindow();

    if (foreground != GetAncestor(host, GA_ROOT))
        return false;

    BOOL visible = FALSE;

    if (
        FAILED(tab->controller->get_IsVisible(
            &visible
        )) ||
        !visible
    ) return false;

    if (!checkPointer)
        return true;

    RECT bounds{};
    POINT point{};

    if (FAILED(tab->controller->get_Bounds(
        &bounds
    ))) return false;

    if (!GetCursorPos(&point))
        return false;

    ScreenToClient(host, &point);

    return PtInRect(&bounds, point) != FALSE;
}

}


// SWV_ADAPTIVE_FIXED_V2

#include <psapi.h>
#include <set>

#pragma comment(lib,"psapi.lib")

namespace swv_adaptive {

static bool minecraft=false;
static bool pressure=false;
static bool battery=false;

static DWORD available=0;
static DWORD total=0;
static ULONGLONG lastSystemSample=0;

static wchar_t status[256]=L"";
static wchar_t stats[256]=L"";

static BOOL CALLBACK detect_game(HWND w,LPARAM data) {
    if(!IsWindowVisible(w))return TRUE;

    wchar_t cls[128]={};

    if(!GetClassNameW(w,cls,128))
        return TRUE;

    if(_wcsicmp(cls,L"LWJGL")&&
       _wcsicmp(cls,L"GLFW30")&&
       _wcsicmp(cls,L"GLFW")&&
       _wcsicmp(cls,L"SunAwtFrame"))
        return TRUE;

    wchar_t title[512]={};
    GetWindowTextW(w,title,512);

    if(!wcsstr(title,L"Minecraft")&&
       !wcsstr(title,L"minecraft"))
        return TRUE;

    DWORD pid=0;
    GetWindowThreadProcessId(w,&pid);

    if(!pid)return TRUE;

    HANDLE process=OpenProcess(
        PROCESS_QUERY_LIMITED_INFORMATION,
        FALSE,pid
    );

    if(!process)return TRUE;

    wchar_t path[4096]={};
    DWORD length=4096;

    BOOL valid=QueryFullProcessImageNameW(
        process,0,path,&length
    );

    CloseHandle(process);

    if(!valid)return TRUE;

    const wchar_t* name=wcsrchr(path,L'\\');
    name=name?name+1:path;

    if(_wcsicmp(name,L"javaw.exe")&&
       _wcsicmp(name,L"java.exe"))
        return TRUE;

    *reinterpret_cast<bool*>(data)=true;
    return FALSE;
}

static void sample_system() {
    ULONGLONG now=GetTickCount64();
    if(lastSystemSample&&now-lastSystemSample<15000)return;
    lastSystemSample=now;

    MEMORYSTATUSEX memory={};
    memory.dwLength=sizeof(memory);

    if(GlobalMemoryStatusEx(&memory)) {
        available=(DWORD)(memory.ullAvailPhys>>20);
        total=(DWORD)(memory.ullTotalPhys>>20);

        if(available<1024)
            pressure=true;
        else if(available>1536)
            pressure=false;
    }

    SYSTEM_POWER_STATUS power={};

    if(GetSystemPowerStatus(&power)) {
        battery=
            power.ACLineStatus==0&&
            power.BatteryLifePercent!=255&&
            power.BatteryLifePercent<=30;
    }

    minecraft=false;

    if(swvAdaptive&&swvGaming)
        EnumWindows(
            detect_game,
            reinterpret_cast<LPARAM>(&minecraft)
        );

    swvConserve=swvAdaptive&&
        (minecraft||pressure||battery);
}

static void sample_browser() {
    int live=0;
    int sleeping=0;
    int parked=0;
    int measured=0;

    std::set<DWORD> ids;
    ids.insert(GetCurrentProcessId());

    for(auto& entry:tabs) {
        auto t=entry.second;

        if(!t||t->closed)continue;

        if(t->parked)
            ++parked;
        else if(t->sleeping)
            ++sleeping;
        else if(t->web)
            ++live;

    }

    if(env) {
        ComPtr<ICoreWebView2Environment8> e8;

        if(SUCCEEDED(env.As(&e8))) {
            ComPtr<ICoreWebView2ProcessInfoCollection> list;

            if(SUCCEEDED(e8->GetProcessInfos(&list))&&list) {
                UINT32 count=0;
                list->get_Count(&count);

                for(UINT32 i=0;i<count;i++) {
                    ComPtr<ICoreWebView2ProcessInfo> info;

                    if(FAILED(list->GetValueAtIndex(i,&info))||
                       !info)continue;

                    INT32 id=0;

                    if(SUCCEEDED(info->get_ProcessId(&id))&&id>0)
                        ids.insert((DWORD)id);
                }
            }
        }
    }

    unsigned long long bytes=0;

    for(DWORD id:ids) {
        HANDLE process=OpenProcess(
            PROCESS_QUERY_LIMITED_INFORMATION|
            PROCESS_VM_READ,
            FALSE,id
        );

        if(!process)continue;

        PROCESS_MEMORY_COUNTERS_EX counters={};
        counters.cb=sizeof(counters);

        if(GetProcessMemoryInfo(
            process,
            reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
            sizeof(counters)
        )) {
            bytes+=counters.PrivateUsage;
            ++measured;
        }

        CloseHandle(process);
    }

    const wchar_t* mode=
        !swvAdaptive?L"Manual":
        minecraft?L"Minecraft":
        pressure?L"Low RAM":
        battery?L"Battery saver":
        L"Balanced";

    swprintf_s(
        status,256,
        L"%ls  |  Available RAM: %lu / %lu MiB  |  Processes: %d",
        mode,available,total,measured
    );

    swprintf_s(
        stats,256,
        L"Private commit: %llu MiB  |  Live: %d  |  Sleeping: %d  |  Parked: %d",
        bytes>>20,live,sleeping,parked
    );
}

}

extern "C" BOOL swv_perf_enabled(void) {
    return swvAdaptive?TRUE:FALSE;
}

extern "C" const wchar_t* swv_perf_status(void) {
    return swv_adaptive::status;
}

extern "C" const wchar_t* swv_perf_stats(void) {
    return swv_adaptive::stats;
}

extern "C" void swv_perf_init(void) {
    DWORD value=1;
    DWORD bytes=sizeof(value);

    if(RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Search WV",
        L"AdaptivePerformance",
        RRF_RT_REG_DWORD,
        nullptr,&value,&bytes
    )!=ERROR_SUCCESS)
        value=1;

    swvAdaptive=value!=0;

    swv_adaptive::sample_system();
}

extern "C" void swv_perf_poll(BOOL dashboard) {
    if(closing)return;

    flush_session_if_due();

    bool previous=swvConserve;

    swv_adaptive::sample_system();

    if((swvConserve||swvGaming)&&spare) {
        spare->Close();
        spare.Reset();
    }

    ULONGLONG now=GetTickCount64();

    for(auto& item:tabs) {
        auto t=item.second;

        if(!t||t->closed)continue;


        if(previous!=swvConserve&&!t->sleeping&&!t->suspending&&!t->parked)
            memory_target(t,t->showing);
        if(!t->web||t->parked||t->showing)
            continue;

        if(t->id==active&&visible)
            continue;

        if(idleMode==2) {
            recycle_tab(t);
            continue;
        }

        if(idleMode!=1||
           t->sleeping||
           t->suspending||
           t->perfRetry&&now<t->perfRetry||
           !t->ready||
           protected_now(t)||
           t->popup||
           t->needsProfile)
            continue;

        if(!t->perfHidden)
            t->perfHidden=now;

        if(now-t->perfHidden<background_delay())
            continue;

        if(now<t->perfRetry)
            continue;

        t->perfRetry=now+30000;

        suspend_tab(t);
    }

    if(dashboard)
        swv_adaptive::sample_browser();
}

extern "C" void swv_perf_toggle(void) {
    swvAdaptive=!swvAdaptive;
    swv_adaptive::lastSystemSample=0;
    if(swv_private()){swv_perf_poll(TRUE);return;}

    DWORD value=swvAdaptive?1:0;

    RegSetKeyValueW(
        HKEY_CURRENT_USER,
        L"Software\\Search WV",
        L"AdaptivePerformance",
        REG_DWORD,&value,sizeof(value)
    );

    swv_perf_poll(TRUE);
}
