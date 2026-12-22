#pragma once
#include <string>
#include <vector>
namespace vault_csv {
inline bool row(const std::wstring& s,size_t& p,std::vector<std::wstring>& out){
 if(p>=s.size())return false;
 out.reserve(32);
 for(;;){
  if(out.size()>=32)return false;
  out.emplace_back();
  auto& f=out.back();
  if(p<s.size()&&s[p]==L'"'){
   ++p;
   for(;;){
    if(p==s.size())return false;
    wchar_t c=s[p++];
    if(c==L'"'){
     if(p==s.size()||s[p]!=L'"')break;
     ++p;
    }
    f+=c;
   }
  }else{
   while(p<s.size()&&s[p]!=L','&&s[p]!=L'\r'&&s[p]!=L'\n'){
    if(s[p]==L'"')return false;
    f+=s[p++];
   }
  }
  if(p==s.size())return true;
  wchar_t next=s[p++];
  if(next==L',')continue;
  if(next==L'\r'&&p<s.size()&&s[p]==L'\n')++p;
  return next==L'\r'||next==L'\n';
 }
}
}
