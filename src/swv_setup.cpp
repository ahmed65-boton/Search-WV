#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <winhttp.h>
#include <stdio.h>
#include <string>

static wchar_t installDir[MAX_PATH], packageDir[MAX_PATH], manifestUrl[2048];

static void message(const wchar_t* title,const wchar_t* text,UINT type=MB_OK){MessageBoxW(NULL,text,title,type|MB_SETFOREGROUND);}
static bool copyTree(const wchar_t* src,const wchar_t* dst){
    CreateDirectoryW(dst,NULL);
    wchar_t pattern[MAX_PATH]; swprintf_s(pattern,L"%ls\\*",src);
    WIN32_FIND_DATAW fd; HANDLE h=FindFirstFileW(pattern,&fd);
    if(h==INVALID_HANDLE_VALUE)return true;
    do{if(!wcscmp(fd.cFileName,L".")||!wcscmp(fd.cFileName,L".."))continue;
        wchar_t a[MAX_PATH],b[MAX_PATH];swprintf_s(a,L"%ls\\%ls",src,fd.cFileName);swprintf_s(b,L"%ls\\%ls",dst,fd.cFileName);
        if(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY){if(!copyTree(a,b)){FindClose(h);return false;}}
        else if(!CopyFileW(a,b,FALSE)){FindClose(h);return false;}
    }while(FindNextFileW(h,&fd));FindClose(h);return true;
}
static bool isHttpsUrl(const wchar_t* url){
    URL_COMPONENTSW u={sizeof(u)}; wchar_t host[256]={},path[4096]={}; u.lpszHostName=host;u.dwHostNameLength=256;u.lpszUrlPath=path;u.dwUrlPathLength=4096;
    return url&&WinHttpCrackUrl(url,(DWORD)wcslen(url),0,&u)&&u.nScheme==INTERNET_SCHEME_HTTPS;
}
static bool setString(HKEY root,const wchar_t* sub,const wchar_t* name,const wchar_t* value){
    HKEY k; if(RegCreateKeyExW(root,sub,0,NULL,0,KEY_SET_VALUE,NULL,&k,NULL)!=ERROR_SUCCESS)return false;
    bool ok=RegSetValueExW(k,name,0,REG_SZ,(const BYTE*)value,(DWORD)((wcslen(value)+1)*sizeof(wchar_t)))==ERROR_SUCCESS;RegCloseKey(k);return ok;
}
static bool findPackage(){
    GetModuleFileNameW(NULL,packageDir,MAX_PATH);wchar_t*p=wcsrchr(packageDir,L'\\');if(p)*p=0;
    const wchar_t* required[]={L"Search WV.exe",L"Search WV Updater.exe",L"Search WV Deletion.exe",L"aria2c.exe"};
    wchar_t file[MAX_PATH];
    for(const wchar_t* name:required){swprintf_s(file,L"%ls\\%ls",packageDir,name);if(GetFileAttributesW(file)==INVALID_FILE_ATTRIBUTES)return false;}
    return true;
}
static bool install(){
    wchar_t local[MAX_PATH];if(!SUCCEEDED(SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,0,local)))return false;
    swprintf_s(installDir,L"%ls\\Programs\\Search WV",local);
    CreateDirectoryW(local,NULL);wchar_t programs[MAX_PATH];swprintf_s(programs,L"%ls\\Programs",local);CreateDirectoryW(programs,NULL);
    if(!copyTree(packageDir,installDir)){message(L"Install failed",L"Could not copy Search WV files.",MB_ICONERROR);return false;}

    wchar_t exe[MAX_PATH],icon[MAX_PATH],updater[MAX_PATH];swprintf_s(exe,L"%ls\\Search WV.exe",installDir);swprintf_s(icon,L"%ls,0",exe);swprintf_s(updater,L"%ls\\Search WV Updater.exe",installDir);
    setString(HKEY_CURRENT_USER,L"Software\\Search WV",L"InstallLocation",installDir);
    setString(HKEY_CURRENT_USER,L"Software\\Search WV",L"DisplayVersion",SWV_VERSION);
    setString(HKEY_CURRENT_USER,L"Software\\Search WV",L"UpdateManifestUrl",manifestUrl);

    HKEY k; if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\SearchWV",0,NULL,0,KEY_SET_VALUE,NULL,&k,NULL)==ERROR_SUCCESS){
        wchar_t uninstall[MAX_PATH];swprintf_s(uninstall,L"\"%ls\\Search WV Deletion.exe\" /uninstall",installDir);
        #define REGSZ(n,v) RegSetValueExW(k,n,0,REG_SZ,(const BYTE*)(v),(DWORD)((wcslen(v)+1)*sizeof(wchar_t)))
        REGSZ(L"DisplayName",L"Search WV");REGSZ(L"DisplayIcon",icon);REGSZ(L"DisplayVersion",SWV_VERSION);REGSZ(L"Publisher",L"Search WV");REGSZ(L"InstallLocation",installDir);REGSZ(L"UninstallString",uninstall);REGSZ(L"NoModify",L"1");REGSZ(L"NoRepair",L"1");
        DWORD size=(DWORD)(wcslen(uninstall)+1)*2;RegSetValueExW(k,L"UninstallString",0,REG_SZ,(const BYTE*)uninstall,size);RegCloseKey(k);
    }

    wchar_t command[MAX_PATH];swprintf_s(command,L"\"%ls\" \"%%1\"",exe);
    setString(HKEY_CURRENT_USER,L"Software\\Classes\\SearchWV.URL",L"",L"Search WV Web Link");setString(HKEY_CURRENT_USER,L"Software\\Classes\\SearchWV.URL",L"URL Protocol",L"");
    setString(HKEY_CURRENT_USER,L"Software\\Classes\\SearchWV.URL\\DefaultIcon",L"",icon);setString(HKEY_CURRENT_USER,L"Software\\Classes\\SearchWV.URL\\shell\\open\\command",L"",command);

    wchar_t start[MAX_PATH];SHGetFolderPathW(NULL,CSIDL_PROGRAMS,NULL,0,start);PathAppendW(start,L"Search WV.lnk");
    IShellLinkW*link=NULL;if(SUCCEEDED(CoCreateInstance(CLSID_ShellLink,NULL,CLSCTX_INPROC_SERVER,IID_IShellLinkW,(void**)&link))){link->SetPath(exe);link->SetDescription(L"Search WV");IPersistFile*p=NULL;if(SUCCEEDED(link->QueryInterface(IID_IPersistFile,(void**)&p))){p->Save(start,TRUE);p->Release();}link->Release();}
    message(L"Search WV installed",L"Search WV has been installed for the current Windows user.",MB_ICONINFORMATION);ShellExecuteW(NULL,L"open",exe,NULL,NULL,SW_SHOWNORMAL);return true;
}
static bool uninstall(){
    wchar_t local[MAX_PATH];SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,0,local);swprintf_s(installDir,L"%ls\\Programs\\Search WV",local);
    RegDeleteTreeW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\SearchWV");
    RegDeleteKeyW(HKEY_CURRENT_USER,L"Software\\RegisteredApplications");
    wchar_t start[MAX_PATH];SHGetFolderPathW(NULL,CSIDL_PROGRAMS,NULL,0,start);PathAppendW(start,L"Search WV.lnk");DeleteFileW(start);
    if(MessageBoxW(NULL,L"Remove Search WV from this Windows user?",L"Search WV",MB_YESNO|MB_ICONQUESTION)!=IDYES)return false;
    wchar_t cmd[MAX_PATH*2];swprintf_s(cmd,L"cmd.exe /d /c timeout /t 2 /nobreak >nul & rmdir /s /q \"%ls\"",installDir);STARTUPINFOW si={sizeof(si)};PROCESS_INFORMATION pi;if(CreateProcessW(NULL,cmd,NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi)){CloseHandle(pi.hThread);CloseHandle(pi.hProcess);}return true;
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,LPWSTR cmd,int){
    CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);manifestUrl[0]=0;
    int argc=0;LPWSTR*a=CommandLineToArgvW(GetCommandLineW(),&argc);
    for(int i=1;i<argc;i++)if(!_wcsicmp(a[i],L"/uninstall")||!_wcsicmp(a[i],L"--uninstall")||!_wcsicmp(a[i],L"/remove")){if(a)LocalFree(a);uninstall();CoUninitialize();return 0;}
    for(int i=1;i<argc;i++){
        if((!_wcsicmp(a[i],L"/manifest")||!_wcsicmp(a[i],L"--manifest"))&&i+1<argc){i++;wcsncpy_s(manifestUrl,2048,a[i],_TRUNCATE);}
    }
    if(manifestUrl[0]&&!isHttpsUrl(manifestUrl)){
        message(L"Install failed",L"The update manifest URL must use HTTPS.",MB_ICONERROR);LocalFree(a);CoUninitialize();return 1;
    }
    if(a)LocalFree(a);
    if(!findPackage()){message(L"Install failed",L"Search WV.exe was not found beside the installer.",MB_ICONERROR);CoUninitialize();return 1;}
    install();CoUninitialize();return 0;
}
