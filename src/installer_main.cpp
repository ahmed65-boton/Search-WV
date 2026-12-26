#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <objbase.h>
#include <string>
#include <vector>
#include "installer_resource.h"
#include "resource.h"

#pragma comment(lib,"comctl32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"advapi32.lib")

static HWND g_window,g_title,g_text,g_accept,g_standard,g_custom,g_path,g_browse;
static HWND g_desktop,g_start,g_updater,g_protocols,g_progress,g_log,g_launch,g_back,g_next;
static int g_page=0;
static std::wstring g_install;
static HFONT g_titleFont=NULL,g_bodyFont=NULL,g_buttonFont=NULL;
static HBRUSH g_brush=NULL,g_pageBrush=NULL,g_buttonBrush=NULL;

static std::wstring knownFolder(REFKNOWNFOLDERID id){
    PWSTR p=NULL;std::wstring out;
    if(SUCCEEDED(SHGetKnownFolderPath(id,0,NULL,&p))&&p){out=p;CoTaskMemFree(p);}return out;
}

static void removeTree(const std::wstring& p){
    wchar_t pat[MAX_PATH];swprintf_s(pat,L"%ls\\*",p.c_str());
    WIN32_FIND_DATAW f;HANDLE h=FindFirstFileW(pat,&f);
    if(h==INVALID_HANDLE_VALUE){RemoveDirectoryW(p.c_str());return;}
    do{if(!wcscmp(f.cFileName,L".")||!wcscmp(f.cFileName,L".."))continue;
        wchar_t c[MAX_PATH];swprintf_s(c,L"%ls\\%ls",p.c_str(),f.cFileName);
        if(f.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)removeTree(c);else DeleteFileW(c);
    }while(FindNextFileW(h,&f));FindClose(h);RemoveDirectoryW(p.c_str());
}

static bool writeResource(int id,const wchar_t* out){
    HRSRC r=FindResourceW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(id),MAKEINTRESOURCEW(RT_RCDATA));
    if(!r)return false;DWORD n=SizeofResource(GetModuleHandleW(NULL),r);HGLOBAL m=LoadResource(GetModuleHandleW(NULL),r);void*d=LockResource(m);if(!d||!n)return false;
    HANDLE h=CreateFileW(out,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);if(h==INVALID_HANDLE_VALUE)return false;
    DWORD w=0;BOOL ok=WriteFile(h,d,n,&w,NULL);CloseHandle(h);return ok&&w==n;
}

static bool setString(HKEY r,const wchar_t*k,const wchar_t*n,const wchar_t*v){
    HKEY h;if(RegCreateKeyExW(r,k,0,NULL,0,KEY_SET_VALUE,NULL,&h,NULL)!=ERROR_SUCCESS)return false;
    bool ok=RegSetValueExW(h,n,0,REG_SZ,(BYTE*)v,(DWORD)((wcslen(v)+1)*sizeof(wchar_t)))==ERROR_SUCCESS;RegCloseKey(h);return ok;
}

static bool shortcut(const wchar_t*lnk,const wchar_t*exe,const wchar_t*icon,const wchar_t*args){
    IShellLinkW*l=NULL;if(FAILED(CoCreateInstance(CLSID_ShellLink,NULL,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&l))))return false;
    l->SetPath(exe);l->SetArguments(args);l->SetDescription(L"Search WV");if(icon&&icon[0])l->SetIconLocation(icon,0);
    IPersistFile*p=NULL;bool ok=false;if(SUCCEEDED(l->QueryInterface(IID_PPV_ARGS(&p)))){ok=SUCCEEDED(p->Save(lnk,TRUE));p->Release();}l->Release();return ok;
}

static bool createDir(const std::wstring&p){
    std::wstring x=p;for(wchar_t&c:x)if(c=='/')c='\\';
    wchar_t tmp[MAX_PATH];wcsncpy_s(tmp,MAX_PATH,x.c_str(),_TRUNCATE);for(wchar_t*c=tmp+3;c&&*c;c++)if(*c=='\\'){*c=0;CreateDirectoryW(tmp,NULL);*c='\\';}return CreateDirectoryW(tmp,NULL)||GetLastError()==ERROR_ALREADY_EXISTS;
}

static DWORD WINAPI installThread(LPVOID){
    SendMessageW(g_progress,PBM_SETRANGE,0,MAKELPARAM(0,100));
    SendMessageW(g_log,EM_SETREADONLY,FALSE,0);
    SendMessageW(g_log,EM_SETSEL,-1,-1);
    auto log=[&](const wchar_t*s){SendMessageW(g_log,EM_REPLACESEL,0,(LPARAM)s);SendMessageW(g_log,EM_REPLACESEL,0,(LPARAM)L"\r\n");};
    std::wstring dir=g_install;createDir(dir);
    const struct Item{int id;const wchar_t*name;}items[]={{IDR_PAYLOAD_SEARCHWV,L"Search WV.exe"},{IDR_PAYLOAD_UPDATER,L"Search WV Updater.exe"},{IDR_PAYLOAD_ARIA2,L"aria2c.exe"},{IDR_PAYLOAD_DELETION,L"Search WV Deletion.exe"}};
    for(int i=0;i<4;i++){wchar_t out[MAX_PATH];swprintf_s(out,L"%ls\\%ls",dir.c_str(),items[i].name);log(out);if(!writeResource(items[i].id,out)){log(L"Failed to extract required payload.");PostMessageW(g_window,WM_APP+1,0,0);return 1;}SendMessageW(g_progress,PBM_SETPOS,(WPARAM)((i+1)*16),0);}
    wchar_t self[MAX_PATH],uninstallPath[MAX_PATH];GetModuleFileNameW(NULL,self,MAX_PATH);swprintf_s(uninstallPath,L"%ls\\Uninstall.exe",dir.c_str());
    if(!CopyFileW(self,uninstallPath,FALSE)){log(L"Could not copy the uninstaller.");PostMessageW(g_window,WM_APP+1,0,0);return 1;}

    std::wstring local=knownFolder(FOLDERID_LocalAppData);std::wstring data=local+L"\\Search WV";createDir(data);
    std::wstring exe=dir+L"\\Search WV.exe";
    std::wstring uninstall=dir+L"\\Uninstall.exe";
    setString(HKEY_CURRENT_USER,L"Software\\Search WV",L"InstallLocation",dir.c_str());
    setString(HKEY_CURRENT_USER,L"Software\\Search WV",L"DisplayVersion",L"0.1.0");

    HKEY k;if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Search WV",0,NULL,0,KEY_SET_VALUE,NULL,&k,NULL)==ERROR_SUCCESS){
        wchar_t v[MAX_PATH];swprintf_s(v,L"\"%ls\" --uninstall",uninstall.c_str());
        RegSetValueExW(k,L"UninstallString",0,REG_SZ,(BYTE*)v,(DWORD)((wcslen(v)+1)*sizeof(wchar_t)));RegSetValueExW(k,L"DisplayName",0,REG_SZ,(BYTE*)L"Search WV",22);RegSetValueExW(k,L"DisplayVersion",0,REG_SZ,(BYTE*)L"0.1.0",12);RegSetValueExW(k,L"InstallLocation",0,REG_SZ,(BYTE*)dir.c_str(),(DWORD)((dir.size()+1)*sizeof(wchar_t)));RegSetValueExW(k,L"Publisher",0,REG_SZ,(BYTE*)L"Search WV",18);DWORD no=1;RegSetValueExW(k,L"NoModify",0,REG_DWORD,(BYTE*)&no,4);RegCloseKey(k);
    }

    if(SendMessageW(g_start,BM_GETCHECK,0,0)==BST_CHECKED){
        wchar_t start[MAX_PATH];SHGetFolderPathW(NULL,CSIDL_PROGRAMS,NULL,0,start);wcscat_s(start,L"\\Search WV.lnk");shortcut(start,exe.c_str(),exe.c_str(),L"");}
    if(SendMessageW(g_desktop,BM_GETCHECK,0,0)==BST_CHECKED){
        wchar_t desk[MAX_PATH];SHGetFolderPathW(NULL,CSIDL_DESKTOPDIRECTORY,NULL,0,desk);wcscat_s(desk,L"\\Search WV.lnk");shortcut(desk,exe.c_str(),exe.c_str(),L"");}
    if(SendMessageW(g_protocols,BM_GETCHECK,0,0)==BST_CHECKED){
        wchar_t cmd[MAX_PATH];swprintf_s(cmd,L"\"%ls\" \"%%1\"",exe.c_str());
        setString(HKEY_CURRENT_USER,L"Software\\Classes\\SearchWV.URL",L"",L"Search WV Web Link");setString(HKEY_CURRENT_USER,L"Software\\Classes\\SearchWV.URL",L"URL Protocol",L"");
        setString(HKEY_CURRENT_USER,L"Software\\Classes\\SearchWV.URL\\shell\\open\\command",L"",cmd);
        setString(HKEY_CURRENT_USER,L"Software\\Clients\\StartMenuInternet\\SearchWV\\Capabilities\\URLAssociations",L"http",L"SearchWV.URL");setString(HKEY_CURRENT_USER,L"Software\\Clients\\StartMenuInternet\\SearchWV\\Capabilities\\URLAssociations",L"https",L"SearchWV.URL");
        setString(HKEY_CURRENT_USER,L"Software\\RegisteredApplications",L"Search WV",L"Software\\Clients\\StartMenuInternet\\SearchWV\\Capabilities");}

    SendMessageW(g_progress,PBM_SETPOS,100,0);log(L"Installation complete.");PostMessageW(g_window,WM_APP+1,1,0);return 0;
}

static void showPage(){
    static const wchar_t*titles[]={L"Welcome",L"GPLv3 / Terms of Service",L"Install Type",L"Custom Options",L"Installing",L"Finish"};
    if(g_page<0||g_page>5)return;
    SetWindowTextW(g_title,titles[g_page]);
    SetWindowTextW(g_next,g_page==5?L"Finish":L"Next");
    ShowWindow(g_accept,SW_HIDE);ShowWindow(g_standard,SW_HIDE);ShowWindow(g_custom,SW_HIDE);ShowWindow(g_path,SW_HIDE);ShowWindow(g_browse,SW_HIDE);ShowWindow(g_desktop,SW_HIDE);ShowWindow(g_start,SW_HIDE);ShowWindow(g_updater,SW_HIDE);ShowWindow(g_protocols,SW_HIDE);ShowWindow(g_progress,SW_HIDE);ShowWindow(g_log,SW_HIDE);ShowWindow(g_launch,SW_HIDE);
    EnableWindow(g_back,g_page>0&&g_page<4);EnableWindow(g_next,TRUE);
    if(g_page==0){SetWindowTextW(g_text,L"Welcome to Search WV. This offline installer includes the browser, updater, downloader, and required licenses.");}
    else if(g_page==1){ShowWindow(g_accept,SW_SHOW);EnableWindow(g_next,SendMessageW(g_accept,BM_GETCHECK,0,0)==BST_CHECKED);
        HRSRC r=FindResourceW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(IDR_PAYLOAD_TOS),MAKEINTRESOURCEW(RT_RCDATA));if(r){DWORD n=SizeofResource(GetModuleHandleW(NULL),r);HGLOBAL m=LoadResource(GetModuleHandleW(NULL),r);const char*txt=(const char*)LockResource(m);if(txt&&n){int chars=MultiByteToWideChar(CP_UTF8,0,txt,(int)n,NULL,0);if(chars>0){std::vector<wchar_t>s((size_t)chars+1);MultiByteToWideChar(CP_UTF8,0,txt,(int)n,s.data(),chars);SetWindowTextW(g_text,s.data());}}}}
    else if(g_page==2){ShowWindow(g_standard,SW_SHOW);ShowWindow(g_custom,SW_SHOW);SetWindowTextW(g_text,L"Choose the install type.");}
    else if(g_page==3){ShowWindow(g_path,SW_SHOW);ShowWindow(g_browse,SW_SHOW);ShowWindow(g_desktop,SW_SHOW);ShowWindow(g_start,SW_SHOW);ShowWindow(g_updater,SW_SHOW);ShowWindow(g_protocols,SW_SHOW);SetWindowTextW(g_path,g_install.c_str());SetWindowTextW(g_text,L"Choose install options.");}
    else if(g_page==4){ShowWindow(g_progress,SW_SHOW);ShowWindow(g_log,SW_SHOW);SetWindowTextW(g_text,L"Installing Search WV...");EnableWindow(g_back,FALSE);EnableWindow(g_next,FALSE);CloseHandle(CreateThread(NULL,0,installThread,NULL,0,NULL));}
    else if(g_page==5){ShowWindow(g_launch,SW_SHOW);SetWindowTextW(g_text,L"Search WV is installed.");SetWindowTextW(g_next,L"Finish");}
}

static void setFonts(HWND w);
static void paintSetup(HWND w,HDC dc);

static LRESULT CALLBACK licenseProc(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
    if(m==WM_KEYDOWN&&wp=='A'&&(GetKeyState(VK_CONTROL)&0x8000)){SendMessageW(h,EM_SETSEL,0,-1);return 0;}
    return DefSubclassProc(h,m,wp,lp);
}

static LRESULT CALLBACK dlg(HWND w,UINT m,WPARAM wp,LPARAM lp){
    switch(m){
    case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);paintSetup(w,dc);EndPaint(w,&ps);return 0;}
    case WM_ERASEBKGND:return 1;
    case WM_CREATE:{
        HINSTANCE i=GetModuleHandleW(NULL);setFonts(w);g_title=CreateWindowW(L"STATIC",L"",WS_CHILD|WS_VISIBLE|SS_LEFT,32,88,600,36,w,NULL,i,NULL);SendMessageW(g_title,WM_SETFONT,(WPARAM)g_titleFont,TRUE);
        g_text=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|ES_NOHIDESEL|WS_VSCROLL,32,132,616,348,w,NULL,i,NULL);SendMessageW(g_text,WM_SETFONT,(WPARAM)g_bodyFont,TRUE);SetWindowSubclass(g_text,licenseProc,1,0);
        g_accept=CreateWindowW(L"BUTTON",L"I accept the GPLv3 and Terms of Service",WS_CHILD|BS_AUTOCHECKBOX,32,492,616,28,w,(HMENU)IDC_ACCEPT,i,NULL);SendMessageW(g_accept,WM_SETFONT,(WPARAM)g_bodyFont,TRUE);
        g_standard=CreateWindowW(L"BUTTON",L"Standard — Recommended",WS_CHILD|BS_AUTORADIOBUTTON|WS_GROUP,32,492,300,30,w,(HMENU)IDC_STANDARD,i,NULL);g_custom=CreateWindowW(L"BUTTON",L"Custom — Choose location and options",WS_CHILD|BS_AUTORADIOBUTTON,344,492,304,30,w,(HMENU)IDC_CUSTOM,i,NULL);SendMessageW(g_standard,WM_SETFONT,(WPARAM)g_bodyFont,TRUE);SendMessageW(g_custom,WM_SETFONT,(WPARAM)g_bodyFont,TRUE);
        g_path=CreateWindowW(L"EDIT",g_install.c_str(),WS_CHILD|ES_AUTOHSCROLL,32,492,488,30,w,(HMENU)IDC_INSTALL_PATH,i,NULL);g_browse=CreateWindowW(L"BUTTON",L"Browse...",WS_CHILD|BS_PUSHBUTTON,532,490,116,32,w,(HMENU)IDC_BROWSE,i,NULL);SendMessageW(g_path,WM_SETFONT,(WPARAM)g_bodyFont,TRUE);SendMessageW(g_browse,WM_SETFONT,(WPARAM)g_buttonFont,TRUE);
        g_desktop=CreateWindowW(L"BUTTON",L"Create Desktop shortcut",WS_CHILD|BS_AUTOCHECKBOX,32,532,616,26,w,(HMENU)IDC_DESKTOP,i,NULL);g_start=CreateWindowW(L"BUTTON",L"Create Start Menu shortcut",WS_CHILD|BS_AUTOCHECKBOX,32,562,616,26,w,(HMENU)IDC_STARTMENU,i,NULL);g_updater=CreateWindowW(L"BUTTON",L"Enable automatic updater",WS_CHILD|BS_AUTOCHECKBOX,32,592,616,26,w,(HMENU)IDC_UPDATETASK,i,NULL);g_protocols=CreateWindowW(L"BUTTON",L"Register HTTP/HTTPS protocols",WS_CHILD|BS_AUTOCHECKBOX,32,622,616,26,w,(HMENU)IDC_PROTOCOLS,i,NULL);
        for(HWND c: {g_desktop,g_start,g_updater,g_protocols})SendMessageW(c,WM_SETFONT,(WPARAM)g_bodyFont,TRUE);
        g_progress=CreateWindowW(PROGRESS_CLASS,L"",WS_CHILD,32,492,616,28,w,(HMENU)IDC_PROGRESS,i,NULL);g_log=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL,32,532,616,118,w,(HMENU)IDC_LOG,i,NULL);SendMessageW(g_log,WM_SETFONT,(WPARAM)g_bodyFont,TRUE);
        g_launch=CreateWindowW(L"BUTTON",L"Launch Search WV",WS_CHILD|BS_AUTOCHECKBOX,32,492,616,28,w,(HMENU)IDC_LAUNCH,i,NULL);SendMessageW(g_launch,BM_SETCHECK,BST_CHECKED,0);SendMessageW(g_launch,WM_SETFONT,(WPARAM)g_bodyFont,TRUE);
        g_back=CreateWindowW(L"BUTTON",L"Back",WS_CHILD|BS_PUSHBUTTON,356,662,96,34,w,(HMENU)IDC_BACK,i,NULL);g_next=CreateWindowW(L"BUTTON",L"Next",WS_CHILD|BS_DEFPUSHBUTTON,464,662,96,34,w,(HMENU)IDC_NEXT,i,NULL);CreateWindowW(L"BUTTON",L"Cancel",WS_CHILD|BS_PUSHBUTTON,572,662,76,34,w,(HMENU)IDC_CANCEL,i,NULL);for(HWND c:{g_back,g_next})SendMessageW(c,WM_SETFONT,(WPARAM)g_buttonFont,TRUE);
        SendMessageW(g_standard,BM_SETCHECK,BST_CHECKED,0);SendMessageW(g_start,BM_SETCHECK,BST_CHECKED,0);SendMessageW(g_protocols,BM_SETCHECK,BST_CHECKED,0);SendMessageW(g_desktop,BM_SETCHECK,BST_CHECKED,0);
        showPage();return 0;}
    case WM_COMMAND:
        if(LOWORD(wp)==IDC_ACCEPT)EnableWindow(g_next,SendMessageW(g_accept,BM_GETCHECK,0,0)==BST_CHECKED);
        else if(LOWORD(wp)==IDC_BROWSE){IFileDialog*d=NULL;if(SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog,NULL,CLSCTX_ALL,IID_PPV_ARGS(&d)))){DWORD o=0;d->GetOptions(&o);d->SetOptions(o|FOS_PICKFOLDERS);IShellItem*s=NULL;if(SUCCEEDED(d->Show(w))&&SUCCEEDED(d->GetResult(&s))){PWSTR p=NULL;if(SUCCEEDED(s->GetDisplayName(SIGDN_FILESYSPATH,&p))){SetWindowTextW(g_path,p);CoTaskMemFree(p);}s->Release();}d->Release();}}
        else if(LOWORD(wp)==IDC_BACK&&g_page>0){g_page--;showPage();}
        else if(LOWORD(wp)==IDC_NEXT){
            if(g_page==5){DestroyWindow(w);return 0;}
            if(g_page==2&&!SendMessageW(g_custom,BM_GETCHECK,0,0))g_page=4;
            else if(g_page==3){wchar_t p[MAX_PATH];GetWindowTextW(g_path,p,MAX_PATH);g_install=p;g_page=4;}
            else ++g_page;
            showPage();
        }
        else if(LOWORD(wp)==IDC_CANCEL)DestroyWindow(w);
        return 0;
    case WM_APP+1:
        if(!wp){MessageBoxW(w,L"Installation failed. Check the log and available disk space, then retry.",L"Search WV Setup",MB_OK|MB_ICONERROR);g_page=3;showPage();return 0;}
        g_page=5;showPage();if(SendMessageW(g_launch,BM_GETCHECK,0,0)==BST_CHECKED){wchar_t e[MAX_PATH];swprintf_s(e,L"%ls\\Search WV.exe",g_install.c_str());ShellExecuteW(w,L"open",e,NULL,g_install.c_str(),SW_SHOWNORMAL);}return 0;
    case WM_CLOSE:DestroyWindow(w);return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;}
    return DefWindowProcW(w,m,wp,lp);
}

static void setFonts(HWND w){
    HDC dc=GetDC(w);int dpi=GetDeviceCaps(dc,LOGPIXELSX);ReleaseDC(w,dc);
    if(g_titleFont)DeleteObject(g_titleFont);if(g_bodyFont)DeleteObject(g_bodyFont);if(g_buttonFont)DeleteObject(g_buttonFont);
    g_titleFont=CreateFontW(MulDiv(23,dpi,96),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI");
    g_bodyFont=CreateFontW(MulDiv(15,dpi,96),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI");
    g_buttonFont=CreateFontW(MulDiv(14,dpi,96),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI");
}

static void paintSetup(HWND w,HDC dc){
    RECT r;GetClientRect(w,&r);HBRUSH white=CreateSolidBrush(RGB(248,250,252));FillRect(dc,&r,white);DeleteObject(white);
    RECT header={0,0,r.right,74};HBRUSH blue=CreateSolidBrush(RGB(32,96,156));FillRect(dc,&header,blue);DeleteObject(blue);
    HGDIOBJ old=SelectObject(dc,g_titleFont);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));
    TextOutW(dc,76,20,L"Search WV",10);
    SelectObject(dc,old);
}

static bool uninstall(){
    wchar_t local[MAX_PATH];SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,0,local);std::wstring dir=std::wstring(local)+L"\\Programs\\Search WV";
    if(MessageBoxW(NULL,L"Remove Search WV and all local browser data?",L"Search WV",MB_YESNO|MB_ICONQUESTION)!=IDYES)return false;
    RegDeleteTreeW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Search WV");RegDeleteTreeW(HKEY_CURRENT_USER,L"Software\\Search WV");RegDeleteTreeW(HKEY_CURRENT_USER,L"Software\\Classes\\SearchWV.URL");HKEY r;if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\RegisteredApplications",0,KEY_SET_VALUE,&r)==ERROR_SUCCESS){RegDeleteValueW(r,L"Search WV");RegCloseKey(r);}wchar_t start[MAX_PATH];SHGetFolderPathW(NULL,CSIDL_PROGRAMS,NULL,0,start);wcscat_s(start,L"\\Search WV.lnk");DeleteFileW(start);wchar_t desk[MAX_PATH];SHGetFolderPathW(NULL,CSIDL_DESKTOPDIRECTORY,NULL,0,desk);wcscat_s(desk,L"\\Search WV.lnk");DeleteFileW(desk);
    std::wstring data=std::wstring(local)+L"\\Search WV";wchar_t command[MAX_PATH*4];swprintf_s(command,L"cmd.exe /d /c timeout /t 2 /nobreak >nul & rmdir /s /q \"%ls\" & rmdir /s /q \"%ls\"",dir.c_str(),data.c_str());STARTUPINFOW si={sizeof(si)};PROCESS_INFORMATION pi={};if(CreateProcessW(NULL,command,NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi)){CloseHandle(pi.hThread);CloseHandle(pi.hProcess);}return true;
}

int WINAPI wWinMain(HINSTANCE i,HINSTANCE,LPWSTR cmd,int){
    CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);INITCOMMONCONTROLSEX ic={sizeof(ic),ICC_PROGRESS_CLASS};InitCommonControlsEx(&ic);
    int n=0;LPWSTR*a=CommandLineToArgvW(GetCommandLineW(),&n);for(int x=1;x<n;x++)if(!_wcsicmp(a[x],L"--uninstall")||!_wcsicmp(a[x],L"/uninstall")){if(a)LocalFree(a);bool ok=uninstall();CoUninitialize();return ok?0:1;}if(a)LocalFree(a);
    wchar_t local[MAX_PATH];SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,0,local);g_install=std::wstring(local)+L"\\Programs\\Search WV";
    WNDCLASSEXW wc={sizeof(wc)};wc.lpfnWndProc=dlg;wc.hInstance=i;wc.hCursor=LoadCursorW(NULL,IDC_ARROW);wc.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);wc.lpszClassName=L"SearchWV.SetupWizard";RegisterClassExW(&wc);
    RECT r;SystemParametersInfoW(SPI_GETWORKAREA,0,&r,0);int x=(r.right-r.left-600)/2,y=(r.bottom-r.top-560)/2;
    HICON icon=LoadIconW(i,MAKEINTRESOURCEW(IDI_SEARCHWV));
    g_window=CreateWindowExW(WS_EX_APPWINDOW,wc.lpszClassName,L"Search WV Setup",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU,x,y,680,720,NULL,NULL,i,NULL);if(!g_window)return 1;
    if(icon){SendMessageW(g_window,WM_SETICON,ICON_BIG,(LPARAM)icon);SendMessageW(g_window,WM_SETICON,ICON_SMALL,(LPARAM)icon);}
    ShowWindow(g_window,SW_SHOW);UpdateWindow(g_window);MSG m;while(GetMessageW(&m,NULL,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}CoUninitialize();return 0;
}
