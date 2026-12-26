#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <string>

static void removeTree(const wchar_t* path){
    wchar_t pattern[MAX_PATH]; swprintf_s(pattern,L"%ls\\*",path);
    WIN32_FIND_DATAW fd; HANDLE h=FindFirstFileExW(pattern,FindExInfoBasic,&fd,FindExSearchNameMatch,NULL,FIND_FIRST_EX_LARGE_FETCH);
    if(h==INVALID_HANDLE_VALUE){RemoveDirectoryW(path);return;}
    do{
        if(!wcscmp(fd.cFileName,L".")||!wcscmp(fd.cFileName,L".."))continue;
        wchar_t child[MAX_PATH]; swprintf_s(child,L"%ls\\%ls",path,fd.cFileName);
        if(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)removeTree(child);
        else{if(fd.dwFileAttributes&FILE_ATTRIBUTE_READONLY)SetFileAttributesW(child,FILE_ATTRIBUTE_NORMAL);DeleteFileW(child);}
    }while(FindNextFileW(h,&fd));
    FindClose(h);RemoveDirectoryW(path);
}

static void removeRegistry(){
    RegDeleteTreeW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\SearchWV");
    RegDeleteTreeW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Search WV");
    RegDeleteTreeW(HKEY_CURRENT_USER,L"Software\\Search WV");
    RegDeleteTreeW(HKEY_CURRENT_USER,L"Software\\Classes\\SearchWV.URL");
    HKEY registered=NULL;
    if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\RegisteredApplications",0,KEY_SET_VALUE,&registered)==ERROR_SUCCESS){
        RegDeleteValueW(registered,L"Search WV");RegCloseKey(registered);
    }
}

static bool runningApp(){
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE)return false;
    PROCESSENTRY32W pe={sizeof(pe)};
    bool found=false;
    if(Process32FirstW(snapshot,&pe))do{
        if(!_wcsicmp(pe.szExeFile,L"Search WV.exe"))found=true;
    }while(!found&&Process32NextW(snapshot,&pe));
    CloseHandle(snapshot);return found;
}

int WINAPI wWinMain(HINSTANCE,HINSTANCE,LPWSTR,int){
    if(MessageBoxW(NULL,L"Delete Search WV, all browser data, downloads history, and cached downloads from this Windows user?\n\nThis cannot be undone.",L"Delete Search WV",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return 0;

    if(runningApp()){
        if(MessageBoxW(NULL,L"Close Search WV before deleting it?",L"Delete Search WV",MB_YESNO|MB_ICONQUESTION)!=IDYES)return 0;
        const wchar_t* names[]={L"Search WV.exe"};
        HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
        if(snapshot!=INVALID_HANDLE_VALUE){
            PROCESSENTRY32W pe={sizeof(pe)};
            if(Process32FirstW(snapshot,&pe))do{
                for(const wchar_t* name:names){
                    if(!_wcsicmp(pe.szExeFile,name)){
                        HANDLE process=OpenProcess(PROCESS_TERMINATE,FALSE,pe.th32ProcessID);
                        if(process){TerminateProcess(process,1);CloseHandle(process);}break;
                    }
                }
            }while(Process32NextW(snapshot,&pe));
            CloseHandle(snapshot);
        }
        Sleep(500);
    }

    removeRegistry();
    wchar_t local[MAX_PATH];SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,0,local);
    wchar_t start[MAX_PATH];SHGetFolderPathW(NULL,CSIDL_PROGRAMS,NULL,0,start);PathAppendW(start,L"Search WV.lnk");DeleteFileW(start);

    wchar_t app[MAX_PATH];swprintf_s(app,L"%ls\\Programs\\Search WV",local);removeTree(app);
    wchar_t data[MAX_PATH];swprintf_s(data,L"%ls\\Search WV",local);removeTree(data);
    wchar_t legacyCache[MAX_PATH];swprintf_s(legacyCache,L"%ls\\SearchWV-Cache",local);removeTree(legacyCache);

    MessageBoxW(NULL,L"Search WV and its local data and cache were deleted.",L"Delete Search WV",MB_OK|MB_ICONINFORMATION);
    return 0;
}
