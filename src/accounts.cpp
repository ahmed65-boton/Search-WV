#include "swv_vault_ui.h"
#include "vault_origin.hpp"
#include <cstring>
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <wincred.h>
#include <string>
#include <vector>
#include "ui.h"

struct Entry {
    std::wstring target;
    std::wstring site;
    std::wstring username;
};

static HWND manager=nullptr;
static HWND vaultList=nullptr;
static HWND siteList=nullptr;
static HWND website=nullptr;
static HWND username=nullptr;
static HWND password=nullptr;
static HWND status=nullptr;

static HFONT font=nullptr;
static HBRUSH bgBrush=nullptr;
static HBRUSH fieldBrush=nullptr;

static COLORREF bg,field,fg,edge,accent;
static int dpi=96;
static int selected=-1;
static bool revealed=false;

static std::vector<Entry> entries;

enum {
    ID_VAULT=100,
    ID_SITE,
    ID_USER,
    ID_PASSWORD,
    ID_NEW,
    ID_SAVE,
    ID_REVEAL,
    ID_DELETE,
    ID_REFRESH,
    ID_REMOVE_SITE,
    ID_CLEAR_SITES,
    ID_CLEAR_ENGINE,
    ID_IMPORT_CSV,
    ID_WINDOWS_PASSKEYS,
    ID_CLOSE
};

static int S(int size) {
    return MulDiv(size,dpi,96);
}

static void note(const wchar_t *text) {
    if(status)SetWindowTextW(status,text);
}

static void mask() {
    revealed=false;

    SendMessageW(password,EM_SETPASSWORDCHAR,L'*',0);
    InvalidateRect(password,nullptr,TRUE);
}

static void blank_form() {
    selected=-1;

    SendMessageW(vaultList,LB_SETCURSEL,-1,0);

    SetWindowTextW(website,L"");
    SetWindowTextW(username,L"");
    SetWindowTextW(password,L"");

    mask();
}

static void reload_vault() {
    entries.clear();

    SendMessageW(vaultList,LB_RESETCONTENT,0,0);

    DWORD count=0;
    PCREDENTIALW *credentials=nullptr;

    if(CredEnumerateW(L"SearchWV/Vault/*",0,&count,&credentials)) {
        for(DWORD i=0;i<count;++i) {
            PCREDENTIALW c=credentials[i];

            if(!c||c->Type!=CRED_TYPE_GENERIC)
                continue;

            Entry e;

            e.target=c->TargetName?c->TargetName:L"";
            e.site=c->Comment?c->Comment:L"";
            e.username=c->UserName?c->UserName:L"";

            std::wstring label=e.site+L"  |  "+e.username;

            SendMessageW(vaultList,LB_ADDSTRING,0,
                (LPARAM)label.c_str());

            entries.push_back(e);
            if(c->CredentialBlob)SecureZeroMemory(c->CredentialBlob,c->CredentialBlobSize);
        }

        CredFree(credentials);
    }

    blank_form();
}

static void load_selection() {
    LRESULT index=SendMessageW(vaultList,LB_GETCURSEL,0,0);

    if(index==LB_ERR || index<0 ||
        (size_t)index>=entries.size())return;

    selected=(int)index;

    const auto &e=entries[selected];

    SetWindowTextW(website,e.site.c_str());
    SetWindowTextW(username,e.username.c_str());
    SetWindowTextW(password,L"");

    mask();
    note(L"Enter a replacement password or use Show / hide to inspect the saved value.");
}

#include "vault_import.inc"
static void save_entry() {
    wchar_t site[256]={0};
    wchar_t user[256]={0};
    wchar_t secret[513]={0};

    GetWindowTextW(website,site,256);
    GetWindowTextW(username,user,256);
    GetWindowTextW(password,secret,513);

    if(!site[0]||!user[0]) {
        note(L"Enter a website and username.");
        SecureZeroMemory(secret,sizeof(secret));
        return;
    }

    std::wstring normalized=swv_login::origin_of(site);
    if(normalized.empty()||normalized.size()>255) {
        note(L"Enter an HTTPS address, including https://");
        SecureZeroMemory(secret,sizeof(secret));return;
    }
    wcscpy_s(site,normalized.c_str());
    int match=-1;
    for(size_t i=0;i<entries.size();++i){
        if(entries[i].username==user && swv_login::origin_of(entries[i].site.c_str())==normalized){
            if(match!=-1 && selected<0){
                note(L"Multiple matches. Select the account to edit.");
                SecureZeroMemory(secret,sizeof(secret));return;
            }
            match=int(i);
        }
    }
    if(selected>=0 && match>=0 && selected!=match){
        note(L"That account already exists. Select it first.");
        SecureZeroMemory(secret,sizeof(secret));return;
    }
    int destination=selected>=0?selected:match;
    if(selected<0 && !secret[0]){
        note(L"Enter a password.");SecureZeroMemory(secret,sizeof(secret));return;
    }
    if(destination>=0 && swv_login::origin_of(entries[destination].site.c_str())!=normalized){
        note(L"Use New to create an account for another website.");
        SecureZeroMemory(secret,sizeof(secret));return;
    }
    std::wstring prompt=destination>=0?L"Update the saved password?":L"Save this password?";
    prompt+=L"\r\n\r\n"+normalized+L"\r\n"+user;
    std::wstring target=destination>=0?entries[destination].target:L"";
    if(swvp_dialog(manager,prompt.c_str(),L"Search WV",MB_YESNO)!=IDYES||!IsWindow(manager)){
        SecureZeroMemory(secret,sizeof(secret));return;
    }
    PCREDENTIALW previous=nullptr;

    if(destination>=0) {

        if(!secret[0])
            CredReadW(target.c_str(),CRED_TYPE_GENERIC,0,&previous);
    } else {
        GUID guid={};
        wchar_t id[64]={0};

        if(FAILED(CoCreateGuid(&guid))||
            !StringFromGUID2(guid,id,64)) {
            SecureZeroMemory(secret,sizeof(secret));
            note(L"Unable to create credential.");
            return;
        }

        target=std::wstring(L"SearchWV/Vault/")+id;
    }

    if(!secret[0] && !previous) {
        SecureZeroMemory(secret,sizeof(secret));
        note(L"Enter a password.");
        return;
    }

    CREDENTIALW c={};

    c.Type=CRED_TYPE_GENERIC;
    c.TargetName=(LPWSTR)target.c_str();
    c.Comment=site;
    c.UserName=user;
    c.Persist=CRED_PERSIST_LOCAL_MACHINE;

    if(secret[0]) {
        c.CredentialBlob=(LPBYTE)secret;
        c.CredentialBlobSize=(DWORD)(wcslen(secret)*sizeof(wchar_t));
    } else {
        c.CredentialBlob=previous->CredentialBlob;
        c.CredentialBlobSize=previous->CredentialBlobSize;
    }

    BOOL saved=CredWriteW(&c,0);

    SecureZeroMemory(secret,sizeof(secret));

    if(previous){if(previous->CredentialBlob)SecureZeroMemory(previous->CredentialBlob,previous->CredentialBlobSize);CredFree(previous);}

    SetWindowTextW(password,L"");

    if(saved) {
        reload_vault();
        note(L"Credential saved in Windows Credential Manager.");
    } else {
        note(L"Windows could not save the credential.");
    }
}

static void reveal_entry() {
    if(revealed) {
        mask();
        return;
    }

    if(GetWindowTextLengthW(password)==0 &&
        selected>=0 && (size_t)selected<entries.size()) {

        PCREDENTIALW c=nullptr;

        if(!CredReadW(entries[selected].target.c_str(),
            CRED_TYPE_GENERIC,0,&c)) {
            note(L"Unable to read password.");
            return;
        }

        wchar_t secret[513]={0};

        size_t chars=c->CredentialBlobSize/sizeof(wchar_t);

        if(chars>512)chars=512;

        memcpy(secret,c->CredentialBlob,chars*sizeof(wchar_t));

        SetWindowTextW(password,secret);

        SecureZeroMemory(secret,sizeof(secret));
        if(c->CredentialBlob)SecureZeroMemory(c->CredentialBlob,c->CredentialBlobSize);
        CredFree(c);
    }

    revealed=true;

    SendMessageW(password,EM_SETPASSWORDCHAR,0,0);
    InvalidateRect(password,nullptr,TRUE);
}

static void delete_entry() {
    if(selected<0||(size_t)selected>=entries.size())return;

    if(swvp_dialog(manager,L"Delete this saved credential?",
        L"Search WV",MB_YESNO|MB_ICONQUESTION)!=IDYES)return;

    if(CredDeleteW(entries[selected].target.c_str(),
        CRED_TYPE_GENERIC,0)) {
        reload_vault();
        note(L"Credential deleted.");
    } else {
        note(L"Unable to delete credential.");
    }
}

static HWND control(const wchar_t *type,const wchar_t *label,
    DWORD style,int id,int x,int y,int w,int h) {

    HWND item=swvp_create(
        0,type,label,WS_CHILD|WS_VISIBLE|style,
        S(x),S(y),S(w),S(h),manager,
        (HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);

    SendMessageW(item,WM_SETFONT,(WPARAM)font,TRUE);

    return item;
}

static void button(const wchar_t *label,int id,
    int x,int y,int w,int h=34) {

    control(L"BUTTON",label,WS_TABSTOP|BS_OWNERDRAW,
        id,x,y,w,h);
}

static LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    switch(msg) {
    case WM_ERASEBKGND: {
        RECT r;
        GetClientRect(hwnd,&r);
        FillRect((HDC)wp,&r,bgBrush);
        return 1;
    }

    case WM_CTLCOLORSTATIC:
        SetTextColor((HDC)wp,fg);
        SetBkColor((HDC)wp,bg);
        return (LRESULT)bgBrush;

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
        SetTextColor((HDC)wp,fg);
        SetBkColor((HDC)wp,field);
        return (LRESULT)fieldBrush;

    case WM_DRAWITEM: {
        auto d=(DRAWITEMSTRUCT*)lp;

        if(d->CtlType!=ODT_BUTTON)break;

        COLORREF fill=(d->itemState&ODS_SELECTED)?accent:field;

        HBRUSH b=CreateSolidBrush(fill);
        HPEN p=CreatePen(PS_SOLID,1,edge);

        HGDIOBJ oldB=SelectObject(d->hDC,b);
        HGDIOBJ oldP=SelectObject(d->hDC,p);

        RoundRect(d->hDC,
            d->rcItem.left,d->rcItem.top,
            d->rcItem.right,d->rcItem.bottom,9,9);

        SelectObject(d->hDC,oldB);
        SelectObject(d->hDC,oldP);

        DeleteObject(b);
        DeleteObject(p);

        wchar_t label[128]={0};
        GetWindowTextW(d->hwndItem,label,128);

        SetBkMode(d->hDC,TRANSPARENT);
        SetTextColor(d->hDC,fg);

        RECT r=d->rcItem;

        DrawTextW(d->hDC,label,-1,&r,
            DT_CENTER|DT_SINGLELINE|DT_VCENTER);

        return TRUE;
    }

    case WM_COMMAND:
        switch(LOWORD(wp)) {
        case ID_VAULT:
            if(HIWORD(wp)==LBN_SELCHANGE)load_selection();
            return 0;

        case ID_NEW:
            blank_form();
            SetFocus(website);
            return 0;

        case ID_WINDOWS_PASSKEYS:
            if((INT_PTR)ShellExecuteW(hwnd,L"open",L"ms-settings:savedpasskeys",nullptr,nullptr,SW_SHOWNORMAL)<=32)
                note(L"Windows passkey settings are unavailable on this system.");
            return 0;
        case ID_IMPORT_CSV: vault_import::run();return 0;
        case ID_SAVE:
            save_entry();
            return 0;

        case ID_REVEAL:
            reveal_entry();
            return 0;

        case ID_DELETE:
            delete_entry();
            return 0;

        case ID_REFRESH:
            view_list_sites(siteList,status);
            return 0;

        case ID_REMOVE_SITE: {
            LRESULT i=SendMessageW(siteList,LB_GETCURSEL,0,0);

            if(i==LB_ERR) {
                note(L"Select a website first.");
                return 0;
            }

            LRESULT length=SendMessageW(siteList,LB_GETTEXTLEN,i,0);

            if(length<1||length>4096)return 0;

            std::vector<wchar_t> domain((size_t)length+1);

            SendMessageW(siteList,LB_GETTEXT,i,
                (LPARAM)domain.data());

            if(swvp_dialog(hwnd,
                L"Remove cookies for this domain? You may be signed out.",
                L"Search WV",MB_YESNO|MB_ICONQUESTION)==IDYES)
                view_forget_site(domain.data(),siteList,status);

            return 0;
        }

        case ID_CLEAR_SITES:
            if(swvp_dialog(hwnd,
                L"Clear all website cookies and site storage? This may sign you out of every website.",
                L"Search WV",MB_YESNO|MB_ICONWARNING)==IDYES)
                view_clear_saved_data(2,siteList,status);

            return 0;

        case ID_CLEAR_ENGINE:
            if(swvp_dialog(hwnd,
                L"Delete all passwords saved by WebView2's automatic password manager?",
                L"Search WV",MB_YESNO|MB_ICONWARNING)==IDYES)
                view_clear_saved_data(1,siteList,status);

            return 0;

        case ID_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        }

        break;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if(password)SetWindowTextW(password,L"");

        manager=nullptr;
        vaultList=nullptr;
        siteList=nullptr;
        password=nullptr;

        entries.clear();

        if(font)DeleteObject(font);
        if(bgBrush)DeleteObject(bgBrush);
        if(fieldBrush)DeleteObject(fieldBrush);

        font=nullptr;
        bgBrush=nullptr;
        fieldBrush=nullptr;

        return 0;
    }

    return DefWindowProcW(hwnd,msg,wp,lp);
}

extern "C" void accounts_open(HWND owner,BOOL dark) {
    if(manager&&IsWindow(manager)) {
        SetForegroundWindow(manager);
        return;
    }

    dpi=GetDpiForWindow(owner);
    if(!dpi)dpi=96;

    bg=dark?RGB(12,17,20):RGB(245,247,248);
    field=dark?RGB(25,34,38):RGB(255,255,255);
    fg=dark?RGB(220,230,232):RGB(27,39,43);
    edge=dark?RGB(39,49,54):RGB(216,224,226);
    accent=dark?RGB(31,57,54):RGB(218,239,232);

    bgBrush=CreateSolidBrush(bg);
    fieldBrush=CreateSolidBrush(field);

    font=CreateFontW(-S(14),0,0,0,FW_NORMAL,
        0,0,0,DEFAULT_CHARSET,0,0,
        CLEARTYPE_QUALITY,0,L"Segoe UI");

    HINSTANCE instance=GetModuleHandleW(nullptr);

    WNDCLASSW wc={};

    wc.lpfnWndProc=proc;
    wc.hInstance=instance;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.lpszClassName=L"SearchWV.Accounts";

    RegisterClassW(&wc);

    RECT ownerRect;
    GetWindowRect(owner,&ownerRect);

    int w=S(920),h=S(610);

    manager=swvp_create(
        WS_EX_TOOLWINDOW,
        wc.lpszClassName,
        L"Search WV - Passwords & accounts",
        WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU,
        ownerRect.left+(ownerRect.right-ownerRect.left-w)/2,
        ownerRect.top+(ownerRect.bottom-ownerRect.top-h)/2,
        w,h,owner,nullptr,instance,nullptr);

    if(!manager)return;

    control(L"STATIC",L"Password vault",0,0,18,15,420,25);

    vaultList=control(L"LISTBOX",L"",
        WS_BORDER|WS_VSCROLL|WS_TABSTOP|LBS_NOTIFY,
        ID_VAULT,18,44,420,150);

    control(L"STATIC",L"Website (https://...)",0,0,18,204,420,22);
    website=control(L"EDIT",L"",
        WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL,
        ID_SITE,18,228,420,29);

    control(L"STATIC",L"Username or email",0,0,18,267,420,22);
    username=control(L"EDIT",L"",
        WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL,
        ID_USER,18,290,420,29);

    control(L"STATIC",L"Password",0,0,18,328,420,22);
    password=control(L"EDIT",L"",
        WS_BORDER|WS_TABSTOP|ES_PASSWORD|ES_AUTOHSCROLL,
        ID_PASSWORD,18,351,420,29);

    SendMessageW(website,EM_SETLIMITTEXT,255,0);
    SendMessageW(username,EM_SETLIMITTEXT,255,0);
    SendMessageW(password,EM_SETLIMITTEXT,512,0);

    button(L"New",ID_NEW,18,392,98);
    button(L"Save",ID_SAVE,124,392,98);
    button(L"Show / hide",ID_REVEAL,230,392,106);
    button(L"Delete",ID_DELETE,344,392,94);

    button(L"Import CSV",ID_IMPORT_CSV,18,437,150);
    button(L"Manage Windows passkeys",ID_WINDOWS_PASSKEYS,176,437,262);

    control(L"STATIC",L"Sites with saved cookies",
        0,0,455,15,420,25);

    siteList=control(L"LISTBOX",L"",
        WS_BORDER|WS_VSCROLL|WS_TABSTOP|LBS_NOTIFY,
        0,455,44,420,240);

    button(L"Refresh",ID_REFRESH,455,295,140);
    button(L"Remove selected cookies",ID_REMOVE_SITE,605,295,270);

    button(L"Clear all website data",ID_CLEAR_SITES,455,341,420);

    control(L"STATIC",L"Previously saved WebView2 data",
        0,0,455,390,420,28);

    button(L"Clear all WebView2 saved passwords",
        ID_CLEAR_ENGINE,455,423,420);

    control(L"STATIC",
        L"Website cookies do not prove an account is currently signed in.",
        0,0,455,465,420,40);

    status=control(L"STATIC",L"Ready",
        0,0,18,512,700,35);

    button(L"Close",ID_CLOSE,755,512,120);

    reload_vault();
    SetWindowTextW(status,L"Click Refresh to load sites with saved cookies.");

    ShowWindow(manager,SW_SHOW);
}

extern "C" void accounts_close(void) {
    if(manager&&IsWindow(manager))
        DestroyWindow(manager);
}

extern "C" BOOL accounts_message(MSG *msg) {
    return manager&&IsWindow(manager)
        ? IsDialogMessageW(manager,msg):FALSE;
}

extern "C" BOOL swv_dark_mode(void);
extern "C" void swv_offer_login(HWND owner,const wchar_t* origin,BOOL ask) {
    if(!IsWindow(owner)||manager||!origin||!*origin)return;
    std::wstring site(origin);
    if(swv_login::origin_of(origin)!=site||site.size()>255)return;
    bool known=false;
    DWORD n=0; PCREDENTIALW* rows=nullptr;
    if(CredEnumerateW(L"SearchWV/Vault/*",0,&n,&rows)){
        for(DWORD i=0;i<n;i++){
            auto c=rows[i];
            if(c->Comment&&swv_login::origin_of(c->Comment)==site)known=true;
            if(c->CredentialBlob)SecureZeroMemory(c->CredentialBlob,c->CredentialBlobSize);
        }
        CredFree(rows);
    }
    if(ask){
        std::wstring q=site+L"\r\n\r\nOpen the Search WV vault to enter your login? Only continue if sign-in succeeded.";
        if(swvp_dialog(owner,q.c_str(),known?L"Update a login?":L"Save a login?",MB_YESNO)!=IDYES)return;
    }
    if(!IsWindow(owner))return;
    accounts_open(owner,swv_dark_mode());
    if(!manager)return;
    SetWindowTextW(website,site.c_str());
    SetFocus(username);
    note(L"Enter your username and password. Save updates the same site and username.");
}
