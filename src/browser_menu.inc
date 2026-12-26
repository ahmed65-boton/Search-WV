// All menus run on the UI thread, outside WebView2 callbacks.
namespace library_ui {
struct Entry {std::wstring url,title;};
static std::vector<Entry> history,closed;
static const wchar_t *key=L"Software\\Search WV\\Bookmarks";
static bool page(const std::wstring& url){
    if(url.size()>8191||url.find_first_of(L"\r\n\t")!=std::wstring::npos)return false;
    if(url.rfind(L"https://",0)!=0&&url.rfind(L"http://",0)!=0)return false;
    auto end=url.find_first_of(L"/?#",url.find(L':')+3);
    return url.substr(0,end).find(L'@')==std::wstring::npos;
}
static std::wstring label(const Entry& e){
    std::wstring s=e.title.empty()?e.url:e.title+L"   -   "+e.url;
    for(auto& c:s)if(c=='&'||c<32)c=' ';
    return s.size()>100?s.substr(0,97)+L"...":s;
}
static void record(std::vector<Entry>& list,Entry e,size_t limit){
    if(!page(e.url))return;
    if(&list==&history&&!list.empty()&&list.front().url==e.url)list.front()=e;
    else list.insert(list.begin(),e);
    if(list.size()>limit)list.resize(limit);
}
static Entry read(const std::shared_ptr<Tab>& t){
    Entry e;if(!t)return e;
    e.url=t->lastURL;
    if(t->web){
        LPWSTR raw=nullptr;
        if(SUCCEEDED(t->web->get_Source(&raw))&&raw)e.url=raw;
        CoTaskMemFree(raw);raw=nullptr;
        if(SUCCEEDED(t->web->get_DocumentTitle(&raw))&&raw)e.title=raw;
        CoTaskMemFree(raw);
    }else if(!t->pending.empty()&&t->pending!=L"about:blank")e.url=t->pending;
    return e;
}
static void note(const wchar_t *msg){swvp_dialog(parent,msg,L"Search WV",MB_OK|MB_ICONINFORMATION);}
static std::vector<Entry> books(){
    std::vector<Entry> list;
    HKEY h;
    if(RegOpenKeyExW(HKEY_CURRENT_USER,key,0,KEY_QUERY_VALUE,&h)!=ERROR_SUCCESS)return list;
    for(DWORD i=0;;++i){
        wchar_t name[64],data[10000];DWORD n=64,size=sizeof(data),type=0;
        LONG result=RegEnumValueW(h,i,name,&n,nullptr,&type,(BYTE*)data,&size);
        if(result==ERROR_NO_MORE_ITEMS)break;
        if(result==ERROR_MORE_DATA)continue;
        if(result!=ERROR_SUCCESS)break;
        if(type!=REG_SZ||size<2||size%2)continue;
        data[size/2-1]=0;
        std::wstring line=data;auto split=line.find(L'\n');
        if(split!=std::wstring::npos&&page(line.substr(0,split)))
            list.push_back({line.substr(0,split),line.substr(split+1)});
    }
    RegCloseKey(h);return list;
}
static void toggle(Entry e,bool removeOnly=false){
    if(swv_private()){note(L"Bookmarks are disabled in private windows.");return;}
    if(!page(e.url)){note(L"Open an HTTP or HTTPS page first.");return;}
    HKEY h;
    if(RegCreateKeyExW(HKEY_CURRENT_USER,key,0,nullptr,0,KEY_QUERY_VALUE|KEY_SET_VALUE,nullptr,&h,nullptr)!=ERROR_SUCCESS){
        note(L"Cannot open bookmarks.");return;
    }
    bool found=false;LONG result=ERROR_SUCCESS;
    for(DWORD i=0;;i++){
        wchar_t name[64],data[10000];DWORD n=64,size=sizeof(data),type=0;
        result=RegEnumValueW(h,i,name,&n,nullptr,&type,(BYTE*)data,&size);
        if(result==ERROR_NO_MORE_ITEMS){result=ERROR_SUCCESS;break;}
        if(result!=ERROR_SUCCESS)break;
        if(type!=REG_SZ||size<2||size%2)continue;
        data[size/2-1]=0;
        if(std::wstring(data).rfind(e.url+L"\n",0)==0){
            found=true;
            if(swvp_dialog(parent,(L"Remove this bookmark?\n"+e.url).c_str(),L"Search WV",MB_YESNO)==IDYES)
                result=RegDeleteValueW(h,name);
            RegCloseKey(h);if(result!=ERROR_SUCCESS)note(L"Cannot remove bookmark.");return;
        }
    }
    if(!found&&!removeOnly&&result==ERROR_SUCCESS){
        GUID guid{};wchar_t name[64]={};
        std::wstring data=e.url+L"\n"+e.title.substr(0,512);
        if(FAILED(CoCreateGuid(&guid))||!StringFromGUID2(guid,name,64))result=ERROR_INVALID_DATA;
        else result=RegSetValueExW(h,name,0,REG_SZ,(BYTE*)data.c_str(),DWORD((data.size()+1)*sizeof(wchar_t)));
    }
    RegCloseKey(h);
    if(result!=ERROR_SUCCESS)note(L"Unable to save bookmark.");
    else if(!removeOnly)note(L"Bookmark saved.");
}
static int pick(HMENU menu,POINT pt){
    int id=int(swv_menu_pick(menu,parent,pt));
    DestroyMenu(menu);return id;
}
static void window(bool priv){
    wchar_t exe[32768]={};
    if(!GetModuleFileNameW(nullptr,exe,32768))return;
    if((INT_PTR)ShellExecuteW(parent,L"open",exe,priv?L"--private":nullptr,nullptr,SW_SHOWNORMAL)<=32)
        note(L"Could not start another window.");
}
static void permissions(POINT pt){
    auto t=current();auto e=read(t);
    if(!page(e.url)||!t||!t->web){note(L"No website open.");return;}
    auto origin=swv_login::origin_of(e.url.c_str());
    bool https=e.url.rfind(L"https://",0)==0;
    if(https&&origin.empty()){note(L"Cannot verify this site address.");return;}
    if(!https)origin=e.url.substr(0,e.url.find_first_of(L"/?#",e.url.find(L':')+3));
    HMENU menu=CreatePopupMenu();
    AppendMenuW(menu,MF_GRAYED,0,label({origin,L""}).c_str());
    AppendMenuW(menu,MF_GRAYED,0,!t->ready?L"Connection not verified":https?L"HTTPS URL - certificate details unavailable":L"HTTP - unencrypted");
    ComPtr<ICoreWebView2Profile4> profile;
    auto basic=get_profile(t);
    const wchar_t *names[]={L"Camera",L"Microphone",L"Location",L"Notifications"};
    COREWEBVIEW2_PERMISSION_KIND types[]={COREWEBVIEW2_PERMISSION_KIND_CAMERA,COREWEBVIEW2_PERMISSION_KIND_MICROPHONE,COREWEBVIEW2_PERMISSION_KIND_GEOLOCATION,COREWEBVIEW2_PERMISSION_KIND_NOTIFICATIONS};
    if(https&&origin.size()<100&&t->ready&&basic&&SUCCEEDED(basic.As(&profile))){
        for(int i=0;i<4;i++){
            HMENU sub=CreatePopupMenu();
            AppendMenuW(sub,MF_STRING,10+i*3,L"Ask again");
            AppendMenuW(sub,MF_STRING,11+i*3,L"Allow");
            AppendMenuW(sub,MF_STRING,12+i*3,L"Block");
            AppendMenuW(menu,MF_POPUP,(UINT_PTR)sub,names[i]);
        }
    }
    int cmd=pick(menu,pt)-10;
    if(cmd<0||cmd>=12||!profile||current()!=t||!t->ready||swv_login::origin_of(read(t).url.c_str())!=origin)return;
    COREWEBVIEW2_PERMISSION_STATE modes[]={COREWEBVIEW2_PERMISSION_STATE_DEFAULT,COREWEBVIEW2_PERMISSION_STATE_ALLOW,COREWEBVIEW2_PERMISSION_STATE_DENY};
    if(cmd%3==1&&swvp_dialog(parent,(L"Allow "+std::wstring(names[cmd/3])+L" for "+origin+L"?").c_str(),L"Search WV",MB_YESNO|MB_DEFBUTTON2)!=IDYES)return;
    HRESULT hr=profile->SetPermissionState(types[cmd/3],origin.c_str(),modes[cmd%3],
        Callback<ICoreWebView2SetPermissionStateCompletedHandler>([](HRESULT hr)->HRESULT{
            PostMessageW(parent,SWV_NOTICE,FAILED(hr)?3:5,0);return S_OK;
        }).Get());
    if(FAILED(hr))PostMessageW(parent,SWV_NOTICE,3,0);
}
}
#include "shortcuts.inc"
extern "C" void view_keep_closed(int id){
    using namespace library_ui;
    record(closed,read(find_tab(id)),24);
}
extern "C" int view_closed_count(void){
    return (int)library_ui::closed.size();
}
extern "C" const wchar_t* view_closed_url(int index){
    if(index<0||index>=int(library_ui::closed.size()))return L"";
    static std::wstring closedURL;
    closedURL=library_ui::closed[index].url;
    return closedURL.c_str();
}
extern "C" void view_clear_window_history(void){
    library_ui::history.clear();
    library_ui::closed.clear();
}
extern "C" void view_menu(int a,POINT pt){
    using namespace library_ui;
    if(a==A_MENU){
        HMENU m=CreatePopupMenu();
        AppendMenuW(m,MF_STRING,A_WINDOW,L"New window\tCtrl+N");
        AppendMenuW(m,MF_STRING,A_PRIVATE,L"New private window\tCtrl+Shift+N");
        AppendMenuW(m,MF_STRING,A_REOPEN,L"Reopen closed tab\tCtrl+Shift+T");
        AppendMenuW(m,MF_STRING,A_HISTORY,L"Window history\tCtrl+H");
        AppendMenuW(m,MF_STRING,801,L"All tabs");
        std::wstring status=L"Block ads and trackers  ("+std::to_wstring(filters::count)+L" blocked)";
        AppendMenuW(m,MF_STRING|(filters::enabled?MF_CHECKED:0),802,status.c_str());
        if(!swv_private()){
            AppendMenuW(m,MF_STRING,803,L"Customize new tab shortcuts");
            AppendMenuW(m,MF_STRING,804,L"Manage Windows passkeys");
            AppendMenuW(m,MF_STRING,805,L"Default browser settings");
            AppendMenuW(m,MF_STRING,A_BOOKMARK,L"Toggle bookmark\tCtrl+D");
            AppendMenuW(m,MF_STRING,A_BOOKS,L"Manage bookmarks\tCtrl+Shift+B");
            AppendMenuW(m,MF_STRING|(nativePasswords?MF_CHECKED:0),800,L"WebView2 password prompts");
        }
        AppendMenuW(m,MF_STRING,A_INFO,L"Connection and permissions");
        AppendMenuW(m,MF_STRING,A_DOWNLOAD,L"Downloads\tCtrl+J");
        AppendMenuW(m,MF_STRING,A_FIND,L"Find in page\tCtrl+F");
        AppendMenuW(m,MF_STRING,A_ZOOM_IN,L"Zoom in\tCtrl++");
        AppendMenuW(m,MF_STRING,A_ZOOM_OUT,L"Zoom out\tCtrl+-");
        AppendMenuW(m,MF_STRING,A_ZOOM_RESET,L"Reset zoom\tCtrl+0");
        AppendMenuW(m,MF_STRING,A_FULL,L"Fullscreen\tF11");
        AppendMenuW(m,MF_STRING|(view_reader_enabled()?MF_CHECKED:0),A_READER,L"Reader mode\tCtrl+Shift+R");
        AppendMenuW(m,MF_STRING,A_TAB_SWITCHER,L"Switch tabs\tCtrl+Shift+A");
        a=pick(m,pt);
    }
    if(a==801){browser_tab_list(pt);return;}
    if(a==802){filters::toggle();return;}
    if(a==803){quick::menu(pt);return;}
    if(a==804||a==805){
        if((INT_PTR)ShellExecuteW(parent,L"open",a==804?L"ms-settings:savedpasskeys":L"ms-settings:defaultapps",nullptr,nullptr,SW_SHOWNORMAL)<=32)
            note(L"This Windows Settings page is unavailable on this version of Windows.");
        return;
    }
    if(a==800&&!swv_private()){
        if(swvp_dialog(parent,nativePasswords?
           L"Switch back to Search WV vault suggestions? WebView2 passwords stay in their own store. Restart all windows to apply.":
           L"Let WebView2 offer password saves, updates and autofill? This replaces custom suggestions and uses a separate store. No passwords will be moved. Restart all windows to apply.",
           L"Password manager",MB_YESNO|MB_DEFBUTTON2)==IDYES){
            DWORD flag=!nativePasswords;
            if(RegSetKeyValueW(HKEY_CURRENT_USER,L"Software\\Search WV",L"NativePasswords",REG_DWORD,&flag,sizeof(flag))!=ERROR_SUCCESS)
                note(L"Could not save password preference.");
        }
    }else if(a==A_WINDOW||a==A_PRIVATE)library_ui::window(a==A_PRIVATE);
    else if(a==A_INFO)permissions(pt);
    else if(a==A_DOWNLOAD){swvd_show(parent);return;}
    else if(a==A_FULL||a==A_FIND||a==A_ZOOM_IN||a==A_ZOOM_OUT||a==A_ZOOM_RESET||a==A_READER||a==A_TAB_SWITCHER)PostMessageW(parent,SWV_ACTION,a,0);
    else if(a==A_BOOKMARK)toggle(read(current()));
    else if(a==A_REOPEN){
        if(closed.empty()){note(L"No closed web tabs in this window.");return;}
        auto e=closed.front();int old=active;
        browser_open(e.url.c_str());
        if(active!=old)closed.erase(closed.begin());
    }else if(a==A_HISTORY){
        PostMessageW(parent,SWV_ACTION,A_HISTORY,0);
    }else if(a==A_BOOKS){
        bool saved=true;
        if(saved&&swv_private()){note(L"Bookmarks are disabled in private windows.");return;}
        auto list=saved?books():history;
        if(list.empty()){note(saved?L"No bookmarks. Press Ctrl+D to save a page.":L"No pages visited yet.");return;}
        HMENU m=CreatePopupMenu();
        if(!saved)AppendMenuW(m,MF_STRING,1,L"Clear window history and recently closed tabs");
        for(size_t i=0;i<list.size();i++){
            if(saved){
                HMENU sub=CreatePopupMenu();
                AppendMenuW(sub,MF_STRING,10+2*i,L"Open in new tab");
                AppendMenuW(sub,MF_STRING,11+2*i,L"Remove bookmark");
                AppendMenuW(m,MF_POPUP,(UINT_PTR)sub,label(list[i]).c_str());
            }else AppendMenuW(m,MF_STRING,10+2*i,label(list[i]).c_str());
        }
        int cmd=pick(m,pt);
        if(cmd==1){history.clear();closed.clear();}
        else if(cmd>=10&&size_t((cmd-10)/2)<list.size()){
            auto e=list[(cmd-10)/2];
            if(cmd%2)toggle(e,true);else browser_open(e.url.c_str());
        }
    }
}
