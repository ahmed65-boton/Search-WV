#pragma once
// Included in swv_login. Only a validated HTTPS origin enters this queue.
struct SaveOffer {
    ComPtr<ICoreWebView2> web;
    HWND host=nullptr;
    std::wstring origin;
    ULONGLONG tick=0;
};
static SaveOffer saveOffer;
static UINT_PTR offerTimer=0;
static void CALLBACK onOffer(HWND,UINT,UINT_PTR id,DWORD){
    if(id!=offerTimer)return;
    KillTimer(nullptr,id);
    offerTimer=0;
    SaveOffer item=std::move(saveOffer);
    saveOffer=SaveOffer{};
    if(GetTickCount64()-item.tick>8000||popupOpen||
       !active(item.web.Get(),item.host,false))return;
    LPWSTR url=nullptr;
    if(FAILED(item.web->get_Source(&url)))return;
    const bool same=origin_of(url)==item.origin;
    CoTaskMemFree(url);
    if(same)swv_offer_login(item.host,item.origin.c_str(),TRUE);
}
static void swv_schedule_offer(ICoreWebView2* web,HWND host,const std::wstring& site){
    if(offerTimer||site.empty()||site.size()>255)return;
    saveOffer.web=web;
    saveOffer.host=host;
    saveOffer.origin=site;
    saveOffer.tick=GetTickCount64();
    offerTimer=SetTimer(nullptr,0,700,onOffer);
    if(!offerTimer)saveOffer=SaveOffer{};
}
