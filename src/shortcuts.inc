namespace quick {
static library_ui::Entry links[6];
static const wchar_t* key=L"Software\\Search WV\\Shortcuts";
static void load(){
    if(swv_private())return;
    for(int i=0;i<6;i++){
        links[i]={};
        wchar_t data[9000]={};DWORD size=sizeof(data);
        if(RegGetValueW(HKEY_CURRENT_USER,key,std::to_wstring(i).c_str(),RRF_RT_REG_SZ,nullptr,data,&size)!=ERROR_SUCCESS)continue;
        std::wstring line=data;auto split=line.find(L'\n');
        if(split!=std::wstring::npos&&library_ui::page(line.substr(0,split)))
            links[i]={line.substr(0,split),line.substr(split+1)};
    }
}
static void menu(POINT pt){
    if(swv_private())return;
    load();
    auto page=library_ui::read(current());
    HMENU m=CreatePopupMenu();
    for(int i=0;i<6;i++){
        auto label=std::to_wstring(i+1)+L"   "+(links[i].url.empty()?L"Empty":library_ui::label(links[i]));
        HMENU sub=CreatePopupMenu();
        AppendMenuW(sub,library_ui::page(page.url)?MF_STRING:MF_GRAYED,10+2*i,L"Use current page");
        AppendMenuW(sub,links[i].url.empty()?MF_GRAYED:MF_STRING,11+2*i,L"Remove");
        AppendMenuW(m,MF_POPUP,(UINT_PTR)sub,label.c_str());
    }
    int cmd=library_ui::pick(m,pt)-10;
    if(cmd<0||cmd>=12)return;
    int i=cmd/2;auto slot=std::to_wstring(i);
    LONG r;
    if(cmd%2)r=RegDeleteKeyValueW(HKEY_CURRENT_USER,key,slot.c_str());
    else{
        if(!library_ui::page(page.url))return;
        std::wstring data=page.url+L"\n"+page.title.substr(0,128);
        r=RegSetKeyValueW(HKEY_CURRENT_USER,key,slot.c_str(),REG_SZ,data.c_str(),DWORD((data.size()+1)*sizeof(wchar_t)));
    }
    if(r!=ERROR_SUCCESS)library_ui::note(L"Could not save shortcut.");
    load();InvalidateRect(parent,nullptr,FALSE);
}
}
extern "C" const wchar_t* view_quick(int i,BOOL title){
    if(swv_private()||i<0||i>=6)return L"";
    auto& e=quick::links[i];
    return (title&&!e.title.empty()?e.title:e.url).c_str();
}
extern "C" void view_refresh_quick(void){quick::load();}
