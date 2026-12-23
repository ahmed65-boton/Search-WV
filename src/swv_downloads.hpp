#pragma once

#include <windows.h>
#include <WebView2.h>
#include <string>

void swvd_attach(ICoreWebView2* web);

extern "C" void swvd_show(HWND owner);
extern "C" void swvd_shutdown(void);

namespace swvd {
void track_web(ICoreWebView2DownloadOperation* op);
bool aria2_add(const std::wstring& uri,const std::wstring& target,const std::wstring& cookies);
}

template<class Controller,class Output>
static HRESULT swvd_get_web(
    Controller&& controller,
    Output&& output
) {
    ICoreWebView2** result = output;

    HRESULT hr =
        controller->get_CoreWebView2(result);

    if (SUCCEEDED(hr) && result && *result)
        swvd_attach(*result);

    return hr;
}
