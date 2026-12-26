#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <wintrust.h>
#include <softpub.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <stdio.h>
#include <string>
#include <vector>

#pragma comment(lib,"wintrust.lib")
#pragma comment(lib,"crypt32.lib")

static bool arg(const wchar_t* s,const wchar_t* name){return !_wcsicmp(s,name);} 

static std::wstring jsonString(const std::wstring& json,const wchar_t* key){
    std::wstring needle=L"\""; needle+=key; needle+=L"\"";
    size_t p=json.find(needle); if(p==std::wstring::npos)return L"";
    p=json.find(L':',p); if(p==std::wstring::npos)return L"";
    p=json.find(L'\"',p); if(p==std::wstring::npos)return L"";
    size_t e=json.find(L'\"',p+1); if(e==std::wstring::npos)return L"";
    std::wstring v=json.substr(p+1,e-p-1);
    for(size_t i=0;i<v.size();i++) if(v[i]==L'\\'&&i+1<v.size()&&v[i+1]==L'/')v.erase(i,1);
    return v;
}

static bool urlParts(const wchar_t* url,wchar_t* host,DWORD hostChars,wchar_t* path,DWORD pathChars,INTERNET_SCHEME& scheme){
    URL_COMPONENTSW u={sizeof(u)}; u.lpszHostName=host; u.dwHostNameLength=hostChars; u.lpszUrlPath=path; u.dwUrlPathLength=pathChars;
    if(!WinHttpCrackUrl(url,(DWORD)wcslen(url),0,&u))return false;
    scheme=u.nScheme; return u.nScheme==INTERNET_SCHEME_HTTP||u.nScheme==INTERNET_SCHEME_HTTPS;
}

static bool allowedDownloadHost(const wchar_t* host,const wchar_t* allowedHost){
    if(!allowedHost||!allowedHost[0]||_wcsicmp(host,allowedHost)==0)return true;
    if(_wcsicmp(allowedHost,L"github.com")==0&&
       (!_wcsicmp(host,L"release-assets.githubusercontent.com")||
        !_wcsicmp(host,L"objects.githubusercontent.com")))return true;
    return false;
}

static bool downloadUrl(const wchar_t* url,const wchar_t* allowedHost,std::vector<BYTE>& out){
    out.clear();
    std::wstring current=url;
    wchar_t host[256]={},path[4096]={}; INTERNET_SCHEME scheme=(INTERNET_SCHEME)0;

    for(int redirect=0;redirect<6;redirect++){
        if(!urlParts(current.c_str(),host,256,path,4096,scheme)||scheme!=INTERNET_SCHEME_HTTPS)return false;
        std::wstring hostLower(host); _wcslwr_s(hostLower.data(),hostLower.size()+1);
        if(!allowedDownloadHost(host,allowedHost))return false;

        HINTERNET session=WinHttpOpen(L"SearchWV-Updater/1.0",WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,NULL,NULL,0); if(!session)return false;
        HINTERNET connect=WinHttpConnect(session,host,INTERNET_DEFAULT_HTTPS_PORT,0); if(!connect){WinHttpCloseHandle(session);return false;}
        HINTERNET request=WinHttpOpenRequest(connect,L"GET",path,NULL,NULL,NULL,WINHTTP_FLAG_SECURE); if(!request){WinHttpCloseHandle(connect);WinHttpCloseHandle(session);return false;}
        DWORD disable=WINHTTP_DISABLE_REDIRECTS;
        WinHttpSetOption(request,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof(disable));

        if(!WinHttpSendRequest(request,NULL,0,NULL,0,0,0)||!WinHttpReceiveResponse(request,NULL)){WinHttpCloseHandle(request);WinHttpCloseHandle(connect);WinHttpCloseHandle(session);return false;}
        DWORD status=0,size=sizeof(status); if(!WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,NULL,&status,&size,NULL)){WinHttpCloseHandle(request);WinHttpCloseHandle(connect);WinHttpCloseHandle(session);return false;}

        if(status>=300&&status<400){
            wchar_t location[4096]={};DWORD locationSize=sizeof(location);
            if(!WinHttpQueryHeaders(request,WINHTTP_QUERY_LOCATION,NULL,location,&locationSize,NULL)||!location[0]){WinHttpCloseHandle(request);WinHttpCloseHandle(connect);WinHttpCloseHandle(session);return false;}
            current=location;
            WinHttpCloseHandle(request);WinHttpCloseHandle(connect);WinHttpCloseHandle(session);
            continue;
        }
        if(status!=200){WinHttpCloseHandle(request);WinHttpCloseHandle(connect);WinHttpCloseHandle(session);return false;}

        for(;;){DWORD available=0;if(!WinHttpQueryDataAvailable(request,&available)||available==0)break;std::vector<BYTE> chunk(available);DWORD read=0;if(!WinHttpReadData(request,chunk.data(),available,&read)||read==0)break;out.insert(out.end(),chunk.begin(),chunk.begin()+read);}
        WinHttpCloseHandle(request);WinHttpCloseHandle(connect);WinHttpCloseHandle(session);return !out.empty();
    }
    return false;
}

// Stream large update archives directly to disk. This keeps peak updater memory
// bounded to one reusable read buffer instead of the full package size.
static bool downloadUrlToFile(const wchar_t* url,const wchar_t* allowedHost,const wchar_t* destination){
    std::wstring current=url;
    wchar_t host[256]={},path[4096]={};INTERNET_SCHEME scheme=(INTERNET_SCHEME)0;
    for(int redirect=0;redirect<6;redirect++){
        if(!urlParts(current.c_str(),host,256,path,4096,scheme)||scheme!=INTERNET_SCHEME_HTTPS)return false;
        if(!allowedDownloadHost(host,allowedHost))return false;
        HINTERNET session=WinHttpOpen(L"SearchWV-Updater/1.0",WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,NULL,NULL,0);
        if(!session)return false;
        HINTERNET connect=WinHttpConnect(session,host,INTERNET_DEFAULT_HTTPS_PORT,0);
        HINTERNET request=connect?WinHttpOpenRequest(connect,L"GET",path,NULL,NULL,NULL,WINHTTP_FLAG_SECURE):NULL;
        if(!request){if(connect)WinHttpCloseHandle(connect);WinHttpCloseHandle(session);return false;}
        DWORD disable=WINHTTP_DISABLE_REDIRECTS;
        WinHttpSetOption(request,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof(disable));
        bool sent=WinHttpSendRequest(request,NULL,0,NULL,0,0,0)&&WinHttpReceiveResponse(request,NULL);
        DWORD status=0,size=sizeof(status);
        bool gotStatus=sent&&WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,NULL,&status,&size,NULL);
        if(!gotStatus){WinHttpCloseHandle(request);WinHttpCloseHandle(connect);WinHttpCloseHandle(session);return false;}
        if(status>=300&&status<400){
            wchar_t location[4096]={};DWORD locationSize=sizeof(location);
            bool got=WinHttpQueryHeaders(request,WINHTTP_QUERY_LOCATION,NULL,location,&locationSize,NULL)&&location[0];
            WinHttpCloseHandle(request);WinHttpCloseHandle(connect);WinHttpCloseHandle(session);
            if(!got)return false;current=location;continue;
        }
        if(status!=200){WinHttpCloseHandle(request);WinHttpCloseHandle(connect);WinHttpCloseHandle(session);return false;}
        HANDLE file=CreateFileW(destination,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_TEMPORARY,NULL);
        if(file==INVALID_HANDLE_VALUE){WinHttpCloseHandle(request);WinHttpCloseHandle(connect);WinHttpCloseHandle(session);return false;}
        std::vector<BYTE> buffer(1024*1024);bool ok=true;DWORD total=0;
        for(;;){DWORD available=0;if(!WinHttpQueryDataAvailable(request,&available)){ok=false;break;}if(!available)break;
            while(available){DWORD want=available>(DWORD)buffer.size()?(DWORD)buffer.size():available;DWORD read=0;
                if(!WinHttpReadData(request,buffer.data(),want,&read)||!read){ok=false;break;}
                DWORD offset=0;while(offset<read){DWORD written=0;if(!WriteFile(file,buffer.data()+offset,read-offset,&written,NULL)||!written){ok=false;break;}offset+=written;}
                if(!ok)break;total+=read;available-=read;
            }
            if(!ok)break;
        }
        FlushFileBuffers(file);CloseHandle(file);WinHttpCloseHandle(request);WinHttpCloseHandle(connect);WinHttpCloseHandle(session);
        if(!ok||!total){DeleteFileW(destination);return false;}return true;
    }
    return false;
}

static bool sha256Hex(const wchar_t* file,std::wstring& hex){
    HANDLE h=CreateFileW(file,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL); if(h==INVALID_HANDLE_VALUE)return false;
    HCRYPTPROV provider=0; HCRYPTHASH hash=0; bool ok=false;
    if(CryptAcquireContextW(&provider,NULL,NULL,PROV_RSA_AES,CRYPT_VERIFYCONTEXT)&&CryptCreateHash(provider,CALG_SHA_256,0,0,&hash)){
        BYTE buffer[65536];DWORD read=0;ok=true;
        while(ReadFile(h,buffer,sizeof(buffer),&read,NULL)&&read){if(!CryptHashData(hash,buffer,read,0)){ok=false;break;}}
        if(ok){BYTE digest[32];DWORD digestSize=sizeof(digest);if(CryptGetHashParam(hash,HP_HASHVAL,digest,&digestSize,0)){static const wchar_t chars[]=L"0123456789abcdef";hex.clear();for(DWORD i=0;i<digestSize;i++){hex+=chars[digest[i]>>4];hex+=chars[digest[i]&15];}}else ok=false;}
    }
    if(hash)CryptDestroyHash(hash);if(provider)CryptReleaseContext(provider,0);CloseHandle(h);return ok;
}

static bool authenticodeThumbprint(const wchar_t* file,std::wstring& hex){
    HCERTSTORE store=NULL; HCRYPTMSG msg=NULL; const void* object=NULL; DWORD encoding=0,content=0,format=0;
    if(!CryptQueryObject(CERT_QUERY_OBJECT_FILE,file,CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED|CERT_QUERY_CONTENT_FLAG_PKCS7_UNSIGNED,
        CERT_QUERY_FORMAT_FLAG_ALL,0,&encoding,&content,&format,&store,&msg,&object))return false;
    PCCERT_CONTEXT first=CertEnumCertificatesInStore(store,NULL);bool ok=false;
    if(first){BYTE thumb[20];DWORD thumbSize=sizeof(thumb);if(CertGetCertificateContextProperty(first,CERT_SHA1_HASH_PROP_ID,thumb,&thumbSize)&&thumbSize==20){
        static const wchar_t chars[]=L"0123456789abcdef";hex.clear();for(DWORD i=0;i<thumbSize;i++){hex+=chars[thumb[i]>>4];hex+=chars[thumb[i]&15];}ok=true;
    }CertFreeCertificateContext(first);}
    if(msg)CryptMsgClose(msg);if(store)CertCloseStore(store,CERT_CLOSE_STORE_CHECK_FLAG);return ok;
}

static bool verifyAuthenticode(const wchar_t* file){
    WINTRUST_FILE_INFO subject={sizeof(subject)};subject.pcwszFilePath=file;
    WINTRUST_DATA trust={sizeof(trust)};trust.dwUIChoice=WTD_UI_NONE;trust.fdwRevocationChecks=WTD_REVOKE_WHOLECHAIN;trust.dwUnionChoice=WTD_CHOICE_FILE;trust.pFile=&subject;trust.dwStateAction=WTD_STATEACTION_VERIFY;trust.dwProvFlags=WTD_CACHE_ONLY_URL_RETRIEVAL;
    GUID action=WINTRUST_ACTION_GENERIC_VERIFY_V2;
    LONG result=WinVerifyTrust((HWND)INVALID_HANDLE_VALUE,&action,&trust);
    trust.dwStateAction=WTD_STATEACTION_CLOSE;WinVerifyTrust((HWND)INVALID_HANDLE_VALUE,&action,&trust);
    return result==ERROR_SUCCESS;
}

static bool removeTree(const wchar_t* path){
    wchar_t pattern[MAX_PATH];swprintf_s(pattern,L"%ls\\*",path);WIN32_FIND_DATAW fd;HANDLE h=FindFirstFileW(pattern,&fd);if(h==INVALID_HANDLE_VALUE){RemoveDirectoryW(path);return true;}
    do{if(!wcscmp(fd.cFileName,L".")||!wcscmp(fd.cFileName,L".."))continue;wchar_t child[MAX_PATH];swprintf_s(child,L"%ls\\%ls",path,fd.cFileName);if(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY){removeTree(child);}else DeleteFileW(child);}while(FindNextFileW(h,&fd));FindClose(h);return RemoveDirectoryW(path)!=0;
}

static bool copyTree(const wchar_t* src,const wchar_t* dst){
    if(!CreateDirectoryW(dst,NULL)&&GetLastError()!=ERROR_ALREADY_EXISTS)return false;
    wchar_t pattern[MAX_PATH];swprintf_s(pattern,L"%ls\\*",src);WIN32_FIND_DATAW fd;HANDLE h=FindFirstFileW(pattern,&fd);if(h==INVALID_HANDLE_VALUE)return true;
    do{if(!wcscmp(fd.cFileName,L".")||!wcscmp(fd.cFileName,L".."))continue;wchar_t a[MAX_PATH],b[MAX_PATH];swprintf_s(a,L"%ls\\%ls",src,fd.cFileName);swprintf_s(b,L"%ls\\%ls",dst,fd.cFileName);if(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY){if(!copyTree(a,b)){FindClose(h);return false;} }else if(!CopyFileW(a,b,FALSE)&&GetLastError()!=ERROR_ALREADY_EXISTS){FindClose(h);return false;}}while(FindNextFileW(h,&fd));FindClose(h);return true;
}

static bool setRegistryVersion(const wchar_t* installVersion){
    HKEY k;if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Search WV",0,NULL,0,KEY_SET_VALUE,NULL,&k,NULL)!=ERROR_SUCCESS)return false;
    bool ok=RegSetValueExW(k,L"DisplayVersion",0,REG_SZ,(const BYTE*)installVersion,(DWORD)((wcslen(installVersion)+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
    HKEY u;if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\SearchWV",0,KEY_SET_VALUE,&u)==ERROR_SUCCESS){RegSetValueExW(u,L"DisplayVersion",0,REG_SZ,(const BYTE*)installVersion,(DWORD)((wcslen(installVersion)+1)*sizeof(wchar_t)));RegCloseKey(u);}RegCloseKey(k);return ok;
}

static bool compareVersion(const wchar_t* a,const wchar_t* b){
    unsigned av[4]={},bv[4]={};swscanf_s(a,L"%u.%u.%u.%u",&av[0],&av[1],&av[2],&av[3]);swscanf_s(b,L"%u.%u.%u.%u",&bv[0],&bv[1],&bv[2],&bv[3]);for(int i=0;i<4;i++)if(av[i]!=bv[i])return av[i]>bv[i];return false;
}

static bool validVersion(const wchar_t* version){unsigned a=0,b=0,c=0,d=0;return swscanf_s(version,L"%u.%u.%u.%u",&a,&b,&c,&d)>=3||swscanf_s(version,L"%u.%u.%u",&a,&b,&c)>=3||swscanf_s(version,L"%u.%u",&a,&b)>=2||swscanf_s(version,L"%u",&a)>=1;}

int WINAPI wWinMain(HINSTANCE,HINSTANCE,LPWSTR,int){
    int argc=0;LPWSTR*args=CommandLineToArgvW(GetCommandLineW(),&argc);std::wstring manifest,manifestSha,packageSha;DWORD waitPid=0;
    for(int i=1;i<argc;i++){if(arg(args[i],L"--manifest")&&i+1<argc)manifest=args[++i];else if(arg(args[i],L"--wait-pid")&&i+1<argc)waitPid=(DWORD)_wtoi(args[++i]);}
    if(args)LocalFree(args);
    if(manifest.empty()){MessageBoxW(NULL,L"No update manifest was configured.",L"Search WV Updater",MB_OK|MB_ICONINFORMATION);return 1;}

    wchar_t mh[256]={},mp[4096]={};INTERNET_SCHEME manifestScheme=(INTERNET_SCHEME)0;if(!urlParts(manifest.c_str(),mh,256,mp,4096,manifestScheme)||manifestScheme!=INTERNET_SCHEME_HTTPS){MessageBoxW(NULL,L"Update URLs must use HTTPS.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}
    std::vector<BYTE> bytes;if(!downloadUrl(manifest.c_str(),mh,bytes)){MessageBoxW(NULL,L"Could not reach the HTTPS update manifest.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}
    int wc=(int)MultiByteToWideChar(CP_UTF8,0,(char*)bytes.data(),(int)bytes.size(),NULL,0);std::wstring json(wc,0);if(wc>0)MultiByteToWideChar(CP_UTF8,0,(char*)bytes.data(),(int)bytes.size(),json.data(),wc);
    std::wstring version=jsonString(json,L"version"),package=jsonString(json,L"package_url"),allowed=jsonString(json,L"allowed_host"),packageShaField=jsonString(json,L"package_sha256"),publisherField=jsonString(json,L"publisher_thumbprint");
    if(!validVersion(version.c_str())||package.empty()||packageShaField.size()!=64||publisherField.size()!=40){MessageBoxW(NULL,L"The update manifest is missing required version, package or publisher verification fields.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}
    for(wchar_t& c:packageShaField){if(c>=L'A'&&c<=L'F')c=(wchar_t)(c-L'A'+L'a');if((c<L'0'||c>L'9')&&(c<L'a'||c>L'f')){packageShaField.clear();break;}}
    if(packageShaField.empty()){MessageBoxW(NULL,L"The package_sha256 manifest field is invalid.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}
    for(wchar_t& c:publisherField){if(c>=L'A'&&c<=L'F')c=(wchar_t)(c-L'A'+L'a');if((c<L'0'||c>L'9')&&(c<L'a'||c<L'f')){publisherField.clear();break;}}
    if(publisherField.empty()){MessageBoxW(NULL,L"The publisher_thumbprint manifest field is invalid.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}

    std::wstring current=L"0.1.0";
#ifdef SWV_VERSION
    current=SWV_VERSION;
#endif
    if(!compareVersion(version.c_str(),current.c_str())){MessageBoxW(NULL,L"Search WV is already up to date.",L"Search WV Updater",MB_OK|MB_ICONINFORMATION);return 0;}

    wchar_t ph[256]={},pp[4096]={};INTERNET_SCHEME packageScheme=(INTERNET_SCHEME)0;if(!urlParts(package.c_str(),ph,256,pp,4096,packageScheme)||packageScheme!=INTERNET_SCHEME_HTTPS){MessageBoxW(NULL,L"The package URL must use HTTPS.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}
    const wchar_t* packageAllowed=allowed.empty()?mh:allowed.c_str();if(_wcsicmp(ph,packageAllowed)!=0){MessageBoxW(NULL,L"The package URL is outside the update manifest's allowed host.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}

    wchar_t prompt[512];swprintf_s(prompt,L"Update Search WV to version %ls?",version.c_str());if(MessageBoxW(NULL,prompt,L"Search WV Updater",MB_YESNO|MB_ICONQUESTION)!=IDYES)return 0;

    wchar_t temp[MAX_PATH],zip[MAX_PATH],extract[MAX_PATH];GetTempPathW(MAX_PATH,temp);swprintf_s(zip,L"%lsSearchWV-%ls-%lu.zip",temp,version.c_str(),GetCurrentProcessId());swprintf_s(extract,L"%lsSearchWV-update-%ls-%lu",temp,version.c_str(),GetCurrentProcessId());
    if(!downloadUrlToFile(package.c_str(),packageAllowed,zip)){DeleteFileW(zip);MessageBoxW(NULL,L"Could not securely download the update package.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}

    std::wstring actualSha;if(!sha256Hex(zip,actualSha)||_wcsicmp(actualSha.c_str(),packageShaField.c_str())!=0){DeleteFileW(zip);MessageBoxW(NULL,L"Package hash verification failed. The update was rejected.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}

    removeTree(extract);wchar_t powershellArgs[2048];swprintf_s(powershellArgs,L"-NoProfile -ExecutionPolicy Bypass -Command \"Remove-Item -LiteralPath '%ls' -Recurse -Force -ErrorAction SilentlyContinue; Expand-Archive -LiteralPath '%ls' -DestinationPath '%ls' -Force\"",extract,zip,extract);wchar_t psCmd[2200];swprintf_s(psCmd,L"powershell.exe %ls",powershellArgs);STARTUPINFOW si={sizeof(si)};PROCESS_INFORMATION process={};if(!CreateProcessW(NULL,psCmd,NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,NULL,&si,&process)){DeleteFileW(zip);MessageBoxW(NULL,L"Could not start secure package extraction.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}WaitForSingleObject(process.hProcess,30000);DWORD extractCode=1;GetExitCodeProcess(process.hProcess,&extractCode);CloseHandle(process.hThread);CloseHandle(process.hProcess);DeleteFileW(zip);if(extractCode!=0){removeTree(extract);MessageBoxW(NULL,L"Package extraction failed. The update was rejected.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}

    wchar_t exe[MAX_PATH];swprintf_s(exe,L"%ls\\Search WV.exe",extract);wchar_t updater[MAX_PATH];swprintf_s(updater,L"%ls\\Search WV Updater.exe",extract);wchar_t setup[MAX_PATH];swprintf_s(setup,L"%ls\\Search WV Setup.exe",extract);wchar_t deletion[MAX_PATH];swprintf_s(deletion,L"%ls\\Search WV Deletion.exe",extract);
    std::wstring exeThumb,updaterThumb,setupThumb,deletionThumb;
    if(GetFileAttributesW(exe)==INVALID_FILE_ATTRIBUTES||!verifyAuthenticode(exe)||!authenticodeThumbprint(exe,exeThumb)||
       !verifyAuthenticode(updater)||!authenticodeThumbprint(updater,updaterThumb)||
       !verifyAuthenticode(setup)||!authenticodeThumbprint(setup,setupThumb)||
       !verifyAuthenticode(deletion)||!authenticodeThumbprint(deletion,deletionThumb)||
       _wcsicmp(exeThumb.c_str(),publisherField.c_str())!=0||
       _wcsicmp(updaterThumb.c_str(),publisherField.c_str())!=0||
       _wcsicmp(setupThumb.c_str(),publisherField.c_str())!=0||
       _wcsicmp(deletionThumb.c_str(),publisherField.c_str())!=0){removeTree(extract);MessageBoxW(NULL,L"Authenticode publisher verification failed. The update was rejected.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}

    if(waitPid){HANDLE old=OpenProcess(SYNCHRONIZE,FALSE,waitPid);if(old){WaitForSingleObject(old,10000);CloseHandle(old);} }

    wchar_t local[MAX_PATH],install[MAX_PATH],backup[MAX_PATH];SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,0,local);swprintf_s(install,L"%ls\\Programs\\Search WV",local);swprintf_s(backup,L"%ls\\Programs\\Search WV.backup",local);removeTree(backup);
    if(!MoveFileW(install,backup)){removeTree(extract);MessageBoxW(NULL,L"Could not prepare the installed copy for update.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}
    // Prefer a same-volume directory rename (near-instant and low-I/O); fall
    // back to a checked recursive copy when the temp and install volumes differ.
    if(!MoveFileW(extract,install)&&!copyTree(extract,install)){removeTree(install);MoveFileW(backup,install);removeTree(extract);MessageBoxW(NULL,L"Could not install the update. The previous version was restored.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}

    setRegistryVersion(version.c_str());swprintf_s(exe,L"%ls\\Search WV.exe",install);
    STARTUPINFOW appStart={sizeof(appStart)};PROCESS_INFORMATION appProcess={};if(!CreateProcessW(exe,NULL,NULL,NULL,FALSE,0,NULL,install,&appStart,&appProcess)){removeTree(install);MoveFileW(backup,install);removeTree(extract);MessageBoxW(NULL,L"The updated browser could not start. The previous version was restored.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}
    DWORD appWait=WaitForSingleObject(appProcess.hProcess,3000);if(appWait==WAIT_OBJECT_0){DWORD code=1;GetExitCodeProcess(appProcess.hProcess,&code);CloseHandle(appProcess.hThread);CloseHandle(appProcess.hProcess);removeTree(install);MoveFileW(backup,install);removeTree(extract);MessageBoxW(NULL,L"The updated browser exited during startup. The previous version was restored.",L"Search WV Updater",MB_OK|MB_ICONERROR);return 1;}
    CloseHandle(appProcess.hThread);CloseHandle(appProcess.hProcess);removeTree(backup);removeTree(extract);MessageBoxW(NULL,L"Search WV was updated successfully.",L"Search WV Updater",MB_OK|MB_ICONINFORMATION);return 0;
}
