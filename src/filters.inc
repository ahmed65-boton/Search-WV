// Match only complete host labels. The opt-in list needs no remote service.
namespace filters {
static const wchar_t* hosts[]={
 L"doubleclick.net",L"googlesyndication.com",L"googleadservices.com",L"google-analytics.com",
 L"adservice.google.com",L"analytics.google.com",L"connect.facebook.net",L"bat.bing.com",
 L"ads.twitter.com",L"ads.linkedin.com",L"scorecardresearch.com",L"hotjar.com",
 L"adnxs.com",L"adsrvr.org",L"criteo.com",L"criteo.net",L"taboola.com",L"outbrain.com",
 L"pubmatic.com",L"rubiconproject.com",L"amazon-adsystem.com",L"quantserve.com",
 L"demdex.net",L"adform.net",L"casalemedia.com",L"openx.net",L"moatads.com"
};
static bool blocked(std::wstring host){
    for(auto& c:host)c=(wchar_t)towlower(c);
    if(!host.empty()&&host.back()==L'.')host.pop_back();
    for(auto h:hosts){
        auto len=wcslen(h);
        if(host==h||(host.size()>len&&host[host.size()-len-1]==L'.'&&
              host.compare(host.size()-len,len,h)==0))return true;
    }
    return false;
}
static bool enabled=false;
static unsigned long long count=0;
static void configure(ICoreWebView2* web,bool on){
    for(auto h:hosts){
        for(auto prefix:{L"*://",L"*://*."}){
            std::wstring pattern=std::wstring(prefix)+h+L"/*";
            if(on)web->AddWebResourceRequestedFilter(pattern.c_str(),COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
            else web->RemoveWebResourceRequestedFilter(pattern.c_str(),COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
        }
    }
}
static void attach(ICoreWebView2* web){
    EventRegistrationToken token{};
    web->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>(
        [](ICoreWebView2*,ICoreWebView2WebResourceRequestedEventArgs *args)->HRESULT{
            if(!enabled||!env||closing)return S_OK;
            COREWEBVIEW2_WEB_RESOURCE_CONTEXT kind{};
            if(FAILED(args->get_ResourceContext(&kind))||kind==COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT)return S_OK;
            ComPtr<ICoreWebView2WebResourceRequest> request;
            LPWSTR url=nullptr;
            if(FAILED(args->get_Request(&request))||!request||FAILED(request->get_Uri(&url))||!url)return S_OK;
            ComPtr<IUri> uri;
            HRESULT hr=CreateUri(url,Uri_CREATE_CANONICALIZE,0,&uri);
            CoTaskMemFree(url);
            BSTR host=nullptr;
            if(FAILED(hr)||!uri||FAILED(uri->GetHost(&host))||!host)return S_OK;
            bool deny=blocked(host);SysFreeString(host);
            if(deny){
                ComPtr<ICoreWebView2WebResourceResponse> response;
                if(SUCCEEDED(env->CreateWebResourceResponse(nullptr,403,L"Blocked by Search WV",L"Cache-Control: no-store",&response))&&
                   response&&SUCCEEDED(args->put_Response(response.Get())))++count;
            }
            return S_OK;
        }).Get(),&token);
    if(enabled)configure(web,true);
}
static void toggle(){
    enabled=!enabled;
    for(auto& item:tabs)if(item.second->web)configure(item.second->web.Get(),enabled);
    DWORD v=enabled;
    if(!swv_private())RegSetKeyValueW(HKEY_CURRENT_USER,L"Software\\Search WV",L"BlockAds",REG_DWORD,&v,sizeof(v));
}
}
