static bool recoveryQueued=false;
static ULONGLONG lastRestart=0;
static bool protected_now(const std::shared_ptr<Tab>& t){
    if(!t)return false;
    for(auto it=t->transfers.begin();it!=t->transfers.end();){
        COREWEBVIEW2_DOWNLOAD_STATE state{};
        BOOL resume=FALSE;
        if(SUCCEEDED((*it)->get_State(&state))&&
           (state==COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS||
           (state==COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED&&SUCCEEDED((*it)->get_CanResume(&resume))&&resume)))
            ++it;
        else it=t->transfers.erase(it);
    }
    if(!t->transfers.empty()||t->popup)return true;
    if(!t->lastURL.empty()) {
        std::wstring lower=t->lastURL;
        std::transform(lower.begin(),lower.end(),lower.begin(),::towlower);
        if(lower.find(L"login")!=std::wstring::npos||lower.find(L"signin")!=std::wstring::npos||
           lower.find(L"checkout")!=std::wstring::npos||lower.find(L"purchase")!=std::wstring::npos)
            return true;
    }
    if(t->opener&&find_tab(t->opener))return true;
    for(auto& item:tabs)if(item.second->opener==t->id&&!item.second->closed)return true;
    return false;
}
extern "C" void view_mute(int id){
    auto t=find_tab(id);if(!t)return;
    ComPtr<ICoreWebView2_8> audio;
    if(t->web&&(FAILED(t->web.As(&audio))||FAILED(audio->put_IsMuted(!t->muted))))return;
    t->muted=!t->muted;browser_muted(id,t->muted);
}
extern "C" void view_stop(void){
    auto t=current();if(t&&t->web)t->web->Stop();
}
static void extra_events(const std::shared_ptr<Tab>& t){
    std::weak_ptr<Tab> weak=t;
    EventRegistrationToken token{};
    ComPtr<ICoreWebView2_8> audio;
    if(t->muted&&SUCCEEDED(t->web.As(&audio)))audio->put_IsMuted(TRUE);
    ComPtr<ICoreWebView2_15> icons;
    if(SUCCEEDED(t->web.As(&icons))){
        icons->add_FaviconChanged(Callback<ICoreWebView2FaviconChangedEventHandler>(
            [weak](ICoreWebView2* sender,IUnknown*)->HRESULT{
                auto tab=weak.lock();if(!tab||tab->closed||closing||sender!=tab->web.Get())return S_OK;
                ComPtr<ICoreWebView2_15> api;
                if(FAILED(tab->web.As(&api)))return S_OK;
                auto serial=++tab->iconSerial;
                api->GetFavicon(COREWEBVIEW2_FAVICON_IMAGE_FORMAT_PNG,
                    Callback<ICoreWebView2GetFaviconCompletedHandler>(
                        [weak,serial](HRESULT hr,IStream *stream)->HRESULT{
                            auto page=weak.lock();
                            if(!page||closing||page->closed||serial!=page->iconSerial||FAILED(hr)||!stream)return S_OK;
                            LARGE_INTEGER zero={};stream->Seek(zero,STREAM_SEEK_SET,nullptr);
                            Gdiplus::Bitmap image(stream,FALSE);
                            HICON icon=nullptr;
                            if(image.GetLastStatus()==Gdiplus::Ok&&image.GetWidth()<=512&&image.GetHeight()<=512&&
                                image.GetHICON(&icon)==Gdiplus::Ok)browser_icon(page->id,icon);
                            return S_OK;
                        }).Get());
                return S_OK;
            }).Get(),&token);
    }
    t->web->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>(
        [weak](ICoreWebView2*,ICoreWebView2ProcessFailedEventArgs* args)->HRESULT{
            auto tab=weak.lock();if(!tab||tab->closed||closing)return S_OK;
            COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
            if(FAILED(args->get_ProcessFailedKind(&kind)))return S_OK;
            if(kind==COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED&&!recoveryQueued){
                recoveryQueued=true;PostMessageW(parent,SWV_RECOVER,0,1);
            }else if(kind==COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED&&!tab->recovering){
                tab->recovering=true;PostMessageW(parent,SWV_RECOVER,tab->id,0);
            }
            return S_OK;
        }).Get(),&token);
}
