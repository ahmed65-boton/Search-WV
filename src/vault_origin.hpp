#pragma once
#include <windows.h>
#include <wrl.h>
#include <urlmon.h>
#include <oleauto.h>
#include <string>
#include <cwctype>
namespace swv_login {
using Microsoft::WRL::ComPtr;
static std::wstring origin_of(const wchar_t* url) {
    if (!url || !*url) return {};

    ComPtr<IUri> uri;

    if (FAILED(CreateUri(
        url,
        Uri_CREATE_CANONICALIZE,
        0,
        uri.GetAddressOf()
    ))) return {};

    BSTR scheme = nullptr;
    BSTR host = nullptr;
    BSTR userInfo = nullptr;

    DWORD port = 0;

    HRESULT sh = uri->GetSchemeName(&scheme);
    HRESULT hh = uri->GetHost(&host);
    HRESULT uh = uri->GetUserInfo(&userInfo);
    HRESULT ph = uri->GetPort(&port);

    std::wstring result;

    if (
        SUCCEEDED(sh) &&
        SUCCEEDED(hh) &&
        SUCCEEDED(uh) &&
        SUCCEEDED(ph) &&
        scheme &&
        host &&
        _wcsicmp(scheme, L"https") == 0 &&
        (!userInfo || !*userInfo) &&
        *host
    ) {
        std::wstring hostname(host);

        for (auto& ch : hostname)
            ch = static_cast<wchar_t>(towlower(ch));

        if (
            hostname.find(L':') != std::wstring::npos &&
            hostname.front() != L'['
        ) {
            hostname = L"[" + hostname + L"]";
        }

        result = L"https://" + hostname;

        if (ph == S_OK && port != 443) {
            result += L":" + std::to_wstring(port);
        }
    }

    SysFreeString(scheme);
    SysFreeString(host);
    SysFreeString(userInfo);

    return result;
}

}
