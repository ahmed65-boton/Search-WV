// UTF-8 export files only. Never inspect browser profiles.
#include <shobjidl.h>
#include <wrl.h>
#include <set>
#include <utility>
#include "vault_csv.hpp"
namespace vault_import {
using namespace Microsoft::WRL;
using namespace std;
struct Buffer {
 vector<char> raw;
 wstring wide;
 ~Buffer(){
  if(!raw.empty())SecureZeroMemory(raw.data(),raw.size());
  if(!wide.empty())SecureZeroMemory(wide.data(),wide.size()*sizeof(wchar_t));
 }
};
struct Row {
 vector<wstring> fields;
 ~Row(){for(auto& f:fields)if(!f.empty())SecureZeroMemory(f.data(),f.size()*sizeof(wchar_t));}
};
static bool load(Buffer& b) {
 ComPtr<IFileOpenDialog> d;
 if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(d.GetAddressOf())))){
  note(L"Cannot open the file picker."); return false;
 }
 COMDLG_FILTERSPEC filter={L"Chrome / LibreWolf CSV",L"*.csv"};
 d->SetFileTypes(1,&filter);
 d->SetTitle(L"Import a password export from Chrome or LibreWolf");
 FILEOPENDIALOGOPTIONS flags{};
 d->GetOptions(&flags);
 d->SetOptions(flags|FOS_FORCEFILESYSTEM|FOS_FILEMUSTEXIST|FOS_DONTADDTORECENT);
 if(FAILED(d->Show(manager)))return false;
 ComPtr<IShellItem> item; PWSTR path=nullptr;
 if(FAILED(d->GetResult(&item))||FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&path)))return false;
 HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 CoTaskMemFree(path);
 if(file==INVALID_HANDLE_VALUE){note(L"Could not read export.");return false;}
 LARGE_INTEGER n{}; DWORD got=0;
 bool ok=GetFileSizeEx(file,&n)&&n.QuadPart>0&&n.QuadPart<=16777216;
 if(ok){
  b.raw.resize(size_t(n.QuadPart));
  ok=ReadFile(file,b.raw.data(),DWORD(b.raw.size()),&got,nullptr)&&got==b.raw.size();
 }
 CloseHandle(file);
 if(!ok){note(L"Select a nonempty CSV file up to 16 MB.");return false;}
 int len=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,b.raw.data(),int(got),nullptr,0);
 b.wide.resize(len);
 if(!len||!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,b.raw.data(),int(got),b.wide.data(),len)
    || b.wide.find(wchar_t(0))!=wstring::npos){note(L"Invalid UTF-8 export.");return false;}
 return true;
}
static bool put(wstring& site,wstring& user,wstring& secret) {
 GUID guid{}; wchar_t id[64]{};
 if(FAILED(CoCreateGuid(&guid))||!StringFromGUID2(guid,id,64))return false;
 wstring target=wstring(L"SearchWV/Vault/")+id;
 CREDENTIALW c{};
 c.Type=CRED_TYPE_GENERIC;c.Persist=CRED_PERSIST_LOCAL_MACHINE;
 c.TargetName=target.data();c.Comment=site.data();c.UserName=user.data();
 c.CredentialBlob=reinterpret_cast<LPBYTE>(secret.data());
 c.CredentialBlobSize=DWORD(secret.size()*sizeof(wchar_t));
 return CredWriteW(&c,0)!=FALSE;
}
static void run(){
 if(!manager)return;
 Buffer b; if(!load(b))return;
 size_t pos=b.wide.front()==0xfeff?1:0;
 Row head;
 if(!vault_csv::row(b.wide,pos,head.fields)){note(L"Invalid CSV header.");return;}
 int url=-1,user=-1,pass=-1;
 for(int i=0;i<int(head.fields.size());i++){
  auto& key=head.fields[i];
  if(!_wcsicmp(key.c_str(),L"url"))url=i;
  if(!_wcsicmp(key.c_str(),L"username"))user=i;
  if(!_wcsicmp(key.c_str(),L"password"))pass=i;
 }
 if(url<0||user<0||pass<0){note(L"CSV needs url, username and password columns.");return;}
 size_t start=pos;
 while(pos<b.wide.size()){
  Row r;
  if(!vault_csv::row(b.wide,pos,r.fields)){note(L"Malformed CSV. Nothing imported.");return;}
 }
 if(swvp_dialog(manager,L"Import HTTPS logins into Search WV? Existing accounts will be skipped. The original CSV contains readable passwords. Delete it after checking your import.",L"Import passwords",MB_YESNO)!=IDYES||!IsWindow(manager))return;
 set<pair<wstring,wstring>> seen;
 DWORD count=0; PCREDENTIALW* all=nullptr;
 if(CredEnumerateW(L"SearchWV/Vault/*",0,&count,&all)){
  for(DWORD i=0;i<count;i++){
   auto e=all[i];
   if(e->Type==CRED_TYPE_GENERIC&&e->Comment&&e->UserName)
    seen.emplace(swv_login::origin_of(e->Comment),e->UserName);
   if(e->CredentialBlob)SecureZeroMemory(e->CredentialBlob,e->CredentialBlobSize);
  }
  CredFree(all);
 }else if(GetLastError()!=ERROR_NOT_FOUND){note(L"Vault unavailable. Nothing imported.");return;}
 int saved=0,duplicate=0,invalid=0,failed=0;
 pos=start;
 while(pos<b.wide.size()){
  Row r;
  if(!vault_csv::row(b.wide,pos,r.fields))break;
  auto& f=r.fields;
  if(f.size()!=head.fields.size()){++invalid;continue;}
  auto site=swv_login::origin_of(f[url].c_str());
  auto& u=f[user];auto& s=f[pass];
  if(site.empty()||site.size()>255||u.empty()||u.size()>255||s.empty()||s.size()>512||
     u.find_first_of(L"\r\n")!=wstring::npos){++invalid;continue;}
  if(seen.count({site,u})){++duplicate;continue;}
  if(put(site,u,s)){seen.emplace(site,u);++saved;}else ++failed;
 }
 reload_vault();
 auto summary=L"Imported "+to_wstring(saved)+L"    Existing "+to_wstring(duplicate)+L"    Unsupported "+to_wstring(invalid)+L"    Failed "+to_wstring(failed);
 note(summary.c_str());
}
}
