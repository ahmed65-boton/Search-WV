#include "swv_vault_ui.h"
// SWVD_ADAPTER_V1
#include "swv_downloads.hpp"
#pragma once

#include <windows.h>
#include <WebView2.h>
#include <wrl.h>
#include <wincred.h>
#include <urlmon.h>
#include <oleauto.h>
#include <string>
#include <vector>
#include <memory>
#include <cwctype>

#include "vault_origin.hpp"

extern "C" void swv_offer_login(HWND,const wchar_t*,BOOL);
namespace swv_login {

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Callback;

static bool active(
    ICoreWebView2* web,
    HWND host,
    bool checkPointer
);

struct Account {
    std::wstring target;
    std::wstring username;
};

struct State {
    unsigned long long generation = 0;
    ULONGLONG lastRequest = 0, lastOffer = 0;
};

struct Request {
    ComPtr<ICoreWebView2> web;
    std::shared_ptr<State> state;
    HWND host = nullptr;
    POINT cursor{};
    std::wstring origin;
    std::wstring token;
    unsigned long long generation = 0;
};

static std::unique_ptr<Request> pending;
static UINT_PTR popupTimer = 0;
static bool popupOpen = false;

static void wipe(std::wstring& value) {
    if (!value.empty()) {
        SecureZeroMemory(
            &value[0],
            value.size() * sizeof(wchar_t)
        );
    }
    value.clear();
}

#include "login_save.h"
static std::wstring web_origin(ICoreWebView2* web) {
    if (!web) return {};

    LPWSTR source = nullptr;

    if (FAILED(web->get_Source(&source)))
        return {};

    auto result = origin_of(source);

    CoTaskMemFree(source);
    return result;
}

static void wipe_credential(PCREDENTIALW entry) {
    if (
        entry &&
        entry->CredentialBlob &&
        entry->CredentialBlobSize
    ) {
        SecureZeroMemory(
            entry->CredentialBlob,
            entry->CredentialBlobSize
        );
    }
}

static std::vector<Account> matching_accounts(
    const std::wstring& origin
) {
    std::vector<Account> accounts;

    if (origin.empty())
        return accounts;

    DWORD count = 0;
    PCREDENTIALW* entries = nullptr;

    if (!CredEnumerateW(
        L"SearchWV/Vault/*",
        0,
        &count,
        &entries
    )) return accounts;

    for (DWORD i = 0; i < count; ++i) {
        auto* entry = entries[i];

        if (
            entry &&
            entry->Type == CRED_TYPE_GENERIC &&
            entry->TargetName &&
            entry->Comment &&
            entry->UserName &&
            origin_of(entry->Comment) == origin &&
            accounts.size() < 1000
        ) {
            accounts.push_back({
                entry->TargetName,
                entry->UserName
            });
        }

        wipe_credential(entry);
    }

    CredFree(entries);

    return accounts;
}

static std::wstring js_string(
    const std::wstring& value
) {
    static constexpr wchar_t hex[] =
        L"0123456789abcdef";

    std::wstring out;
    out.reserve(value.size() * 6 + 2);
    out.push_back(L'"');

    for (wchar_t ch : value) {
        unsigned int n =
            static_cast<unsigned short>(ch);

        out += L"\\u";
        out.push_back(hex[(n >> 12) & 15]);
        out.push_back(hex[(n >> 8) & 15]);
        out.push_back(hex[(n >> 4) & 15]);
        out.push_back(hex[n & 15]);
    }

    out.push_back(L'"');
    return out;
}

static std::wstring menu_text(
    const std::wstring& input
) {
    std::wstring result;

    for (wchar_t ch : input) {
        if (ch < 32 || ch == 127)
            continue;

        // Remove direction-changing characters.
        if (
            (ch >= 0x202A && ch <= 0x202E) ||
            (ch >= 0x2066 && ch <= 0x2069)
        ) continue;

        if (ch == L'&')
            result += L"&&";
        else
            result.push_back(ch);

        if (result.size() >= 180)
            break;
    }

    if (result.empty())
        result = L"(No username)";

    return result;
}

static const wchar_t* detector = LR"SWVJS(
(() => {
    'use strict';

    if (window.top !== window) return;
    if (location.protocol !== 'https:') return;
    if (!window.chrome || !window.chrome.webview) return;
    if (Object.prototype.hasOwnProperty.call(
        window, '__swvLoginFillV3'
    )) return;

    let pending = null;
    let sequence = 0;
    let filled = false;
    let editedByUser = false;
    document.addEventListener('input', e=>{
        if(e.isTrusted && e.target instanceof HTMLInputElement && e.target.type==='password')
            editedByUser=true;
    },true);
    document.addEventListener('submit', e=>{
        if(!e.isTrusted || !navigator.userActivation.isActive || (filled && !editedByUser)) return;
        const form=e.target;
        if(!(form instanceof HTMLFormElement))return;
        const list=Array.from(form.elements).filter(x=>x.type==='password' && visible(x));
        if(list.length!==1 || !passwordField(list[0]) || !safeForm(list[0]))return;
        if(e.submitter?.hasAttribute('formaction') && new URL(e.submitter.formAction).origin!==location.origin)return;
        window.chrome.webview.postMessage('SWV_LOGIN_V3:offer');
    },true);

    const setter = Object.getOwnPropertyDescriptor(
        HTMLInputElement.prototype, 'value'
    ).set;

    function visible(el) {
        if (!(el instanceof HTMLInputElement))
            return false;

        if (
            !el.isConnected ||
            el.disabled ||
            el.readOnly ||
            el.type === 'hidden'
        ) return false;

        const rect = el.getBoundingClientRect();
        const css = getComputedStyle(el);

        return rect.width > 0 &&
               rect.height > 0 &&
               css.display !== 'none' &&
               css.visibility !== 'hidden';
    }

    function passwordField(el) {
        if (!visible(el) || el.type !== 'password')
            return false;

        if (el.autocomplete === 'new-password')
            return false;

        return !/confirm|repeat|new.?password/i.test(
            el.name + ' ' + el.id
        );
    }

    function usernameField(el) {
        if (!visible(el)) return false;

        if (el.autocomplete === 'username')
            return true;

        return ['text', 'email', 'tel'].includes(
            el.type
        ) && !/search|captcha|otp|code/i.test(
            el.name + ' ' + el.id
        );
    }

    function safeForm(el) {
        try {
            if (location.protocol !== 'https:')
                return false;

            if (!el.form)
                return true;

            return new URL(
                el.form.action || location.href,
                location.href
            ).origin === location.origin;
        } catch (_) {
            return false;
        }
    }

    function loginGroup(target) {
        if (!(target instanceof HTMLInputElement) ||
            (target.type !== 'password' && target.autocomplete !== 'username' &&
             !['text','email','tel'].includes(target.type))) return null;
        if (!visible(target) || !safeForm(target))
            return null;

        const fields = Array.from(
            target.form ? target.form.elements : document.querySelectorAll('input')
        ).filter(el =>
            el instanceof HTMLInputElement && el.form === target.form &&
            (el.type === 'password' || el.autocomplete === 'username' ||
             ['text','email','tel'].includes(el.type)) && visible(el)
        );

        const passwords = fields.filter(
            el => el.type === 'password'
        );

        // Avoid password-change and registration forms
        // containing multiple password inputs.
        if (passwords.length > 1)
            return null;

        if (
            passwords.length === 1 &&
            !passwordField(passwords[0])
        ) return null;

        const pass = passwords[0] || null;

        if (target.type === 'password') {

            if (target !== pass)
                return null;

            const usernames = fields.filter(
                usernameField
            );

            const user =
                usernames.find(
                    el => el.autocomplete === 'username'
                ) ||
                usernames.find(
                    el => el.type === 'email'
                ) ||
                fields.slice(0,fields.indexOf(target)).filter(
                    usernameField
                ).pop() ||
                null;

            return { user, pass };
        }

        if (!usernameField(target))
            return null;

        // Username-only login pages must explicitly
        // identify the field as a username.
        if (!pass && target.autocomplete !== 'username')
            return null;

        return {
            user: target,
            pass
        };
    }

    function change(el, value) {
        if (!visible(el) || !safeForm(el))
            return false;

        setter.call(el, value);

        el.dispatchEvent(
            new Event('input', { bubbles: true })
        );

        el.dispatchEvent(
            new Event('change', { bubbles: true })
        );

        return true;
    }

    Object.defineProperty(
        window,
        '__swvLoginFillV3',
        {
            configurable: false,
            writable: false,

            value: function(origin, token, user, pass) {
                if (
                    window.top !== window ||
                    location.origin !== origin ||
                    !pending ||
                    pending.token !== token ||
                    performance.now() - pending.time >
                        60000
                ) return false;

                const target = pending.target;
                pending = null;

                const group = loginGroup(target);
                if (!group) return false;

                let changed = false;

                if (group.user)
                    changed = change(group.user, user);

                if (
                    group.pass &&
                    location.origin === origin &&
                    passwordField(group.pass) &&
                    safeForm(group.pass)
                ) {
                    changed =
                        change(group.pass, pass) ||
                        changed;
                }

                if(changed){filled=true;editedByUser=false;}
                return changed;
            }
        }
    );

    document.addEventListener(
        'pointerup',
        event => {
            if (!event.isTrusted || event.button !== 0)
                return;

            const target = event.target;

            if (!loginGroup(target))
                return;

            const token = String(++sequence);

            pending = {
                target,
                token,
                time: performance.now()
            };

            window.chrome.webview.postMessage(
                'SWV_LOGIN_V3:' + token
            );
        },
        true
    );
})();
)SWVJS";

static void fill_account(
    Request& request,
    const Account& account
) {
    if (
        !active(request.web.Get(), request.host, false) ||
        request.generation != request.state->generation ||
        web_origin(request.web.Get()) != request.origin
    ) return;

    PCREDENTIALW entry = nullptr;

    if (!CredReadW(
        account.target.c_str(),
        CRED_TYPE_GENERIC,
        0,
        &entry
    )) return;

    if (
        !entry ||
        !entry->Comment ||
        !entry->UserName ||
        origin_of(entry->Comment) != request.origin ||
        account.username != entry->UserName ||
        !entry->CredentialBlob ||
        entry->CredentialBlobSize == 0 ||
        entry->CredentialBlobSize % sizeof(wchar_t) != 0
    ) {
        wipe_credential(entry);
        if (entry) CredFree(entry);
        return;
    }

    const auto* chars = reinterpret_cast<const wchar_t*>(
        entry->CredentialBlob
    );

    std::wstring password(
        chars,
        entry->CredentialBlobSize / sizeof(wchar_t)
    );

    while (!password.empty() &&
           password.back() == L'\0') {
        password.pop_back();
    }

    wipe_credential(entry);
    CredFree(entry);

    auto encoded = js_string(password);

    std::wstring script =
        L"(()=>{if(window.top!==window||"
        L"location.origin!==" +
        js_string(request.origin) +
        L")return false;"
        L"if(typeof window.__swvLoginFillV3"
        L"!== 'function')return false;"
        L"return window.__swvLoginFillV3(" +
        js_string(request.origin) + L"," +
        js_string(request.token) + L"," +
        js_string(account.username) + L"," +
        encoded + L");})()";

    // Fill only after explicit native menu selection.
    request.web->ExecuteScript(
        script.c_str(),
        Callback<
            ICoreWebView2ExecuteScriptCompletedHandler
        >(
            [](HRESULT, LPCWSTR) -> HRESULT {
                return S_OK;
            }
        ).Get()
    );

    wipe(password);
    wipe(encoded);
    wipe(script);
}

static void CALLBACK show_popup(
    HWND,
    UINT,
    UINT_PTR timer,
    DWORD
) {
    KillTimer(nullptr, timer);
    popupTimer = 0;

    auto request = std::move(pending);

    if (!request || popupOpen)
        return;

    if (
        !active(
            request->web.Get(),
            request->host,
            true
        ) ||
        request->generation !=
            request->state->generation ||
        web_origin(request->web.Get()) !=
            request->origin
    ) return;

    auto accounts = matching_accounts(
        request->origin
    );



    if(accounts.empty())return;
    HMENU menu = CreatePopupMenu();

    if (!menu)
        return;

    std::wstring heading =
        L"Saved passwords: " +
        menu_text(request->origin);

    AppendMenuW(
        menu,
        MF_STRING | MF_DISABLED | MF_GRAYED,
        0,
        heading.c_str()
    );

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    for (size_t i = 0; i < accounts.size(); ++i) {
        auto label = menu_text(accounts[i].username);

        AppendMenuW(
            menu,
            MF_STRING,
            static_cast<UINT_PTR>(100 + i),
            label.c_str()
        );
    }

    AppendMenuW(menu,MF_STRING,81,L"+  Save or update a login...");
    popupOpen = true;

    // Offset the popup from the actual mouse position so
    // the initial click cannot also choose a password.
    UINT selected = swvp_picker(
        menu,
        TPM_RETURNCMD |
        TPM_NONOTIFY |
        TPM_LEFTALIGN |
        TPM_TOPALIGN,
        request->cursor.x + 8,
        request->cursor.y + 18,
        request->host,
        nullptr
    );

    DestroyMenu(menu);
    popupOpen = false;
    if(selected==81 && request->generation==request->state->generation &&
       web_origin(request->web.Get())==request->origin && active(request->web.Get(),request->host,false)){
        swv_offer_login(request->host,request->origin.c_str(),FALSE);
        return;
    }

    if (
        selected >= 100 &&
        static_cast<size_t>(selected - 100) <
            accounts.size()
    ) {
        fill_account(
            *request,
            accounts[selected - 100]
        );
    }
}

static void attach(
    ICoreWebView2* web,
    HWND host
) {
    if (!web || !host)
        return;

    auto state = std::make_shared<State>();

    EventRegistrationToken token{};

    ComPtr<ICoreWebView2Settings> settings;

    if (SUCCEEDED(web->get_Settings(
        settings.GetAddressOf()
    ))) {
        settings->put_IsWebMessageEnabled(TRUE);
    }

    web->add_NavigationStarting(
        Callback<
            ICoreWebView2NavigationStartingEventHandler
        >(
            [state](
                ICoreWebView2*,
                ICoreWebView2NavigationStartingEventArgs*
            ) -> HRESULT {
                ++state->generation;
                return S_OK;
            }
        ).Get(),
        &token
    );

    web->AddScriptToExecuteOnDocumentCreated(
        detector,
        Callback<
            ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler
        >(
            [](HRESULT, LPCWSTR) -> HRESULT {
                return S_OK;
            }
        ).Get()
    );

    // Fallback for a first navigation that finishes before
    // document-created script registration completes.
    web->add_NavigationCompleted(
        Callback<
            ICoreWebView2NavigationCompletedEventHandler
        >(
            [](
                ICoreWebView2* sender,
                ICoreWebView2NavigationCompletedEventArgs* args
            ) -> HRESULT {

                BOOL success = FALSE;
                args->get_IsSuccess(&success);

                if (success &&
                    !web_origin(sender).empty()) {
                    sender->ExecuteScript(
                        detector,
                        Callback<
                          ICoreWebView2ExecuteScriptCompletedHandler
                        >(
                            [](HRESULT, LPCWSTR)
                                -> HRESULT {
                                return S_OK;
                            }
                        ).Get()
                    );
                }

                return S_OK;
            }
        ).Get(),
        &token
    );

    web->add_WebMessageReceived(
        Callback<
            ICoreWebView2WebMessageReceivedEventHandler
        >(
            [state, host](
                ICoreWebView2* sender,
                ICoreWebView2WebMessageReceivedEventArgs* args
            ) -> HRESULT {

                if (
                    popupOpen ||
                    pending ||
                    !active(sender, host, false)
                ) return S_OK;

                LPWSTR raw = nullptr;

                if (FAILED(
                    args->TryGetWebMessageAsString(&raw)
                )) return S_OK;

                std::wstring message =
                    raw ? raw : L"";

                CoTaskMemFree(raw);

                const std::wstring prefix =
                    L"SWV_LOGIN_V3:";

                if (message.compare(
                    0, prefix.size(), prefix
                ) != 0) return S_OK;

                auto value =
                    message.substr(prefix.size());

                const bool offer=value==L"offer";
                if (!offer && !active(sender,host,true))return S_OK;
                if (!offer && (
                    value.empty() ||
                    value.size() > 15 ||
                    value.find_first_not_of(
                        L"0123456789"
                    ) != std::wstring::npos
                )) return S_OK;

                LPWSTR source = nullptr;

                if (FAILED(args->get_Source(&source)))
                    return S_OK;

                auto origin = origin_of(source);
                CoTaskMemFree(source);

                if (
                    origin.empty() ||
                    origin != web_origin(sender)
                ) return S_OK;

                LASTINPUTINFO last{};
                last.cbSize = sizeof(last);

                if (
                    !GetLastInputInfo(&last) ||
                    GetTickCount() - last.dwTime > 1500
                ) return S_OK;

                auto now = GetTickCount64();

                if(offer){
                    if(now-state->lastOffer<5000)return S_OK;
                    state->lastOffer=now;
                    swv_schedule_offer(sender,host,origin);
                    return S_OK;
                }
                if (now - state->lastRequest < 800)
                    return S_OK;

                state->lastRequest = now;

                auto request =
                    std::make_unique<Request>();

                request->web = sender;
                request->state = state;
                request->host = host;
                request->origin = origin;
                request->token = value;
                request->generation =
                    state->generation;

                GetCursorPos(&request->cursor);

                pending = std::move(request);

                // Defer native popup until the WebView2
                // event handler has completely returned.
                popupTimer = SetTimer(
                    nullptr,
                    0,
                    40,
                    show_popup
                );

                if (!popupTimer)
                    pending.reset();

                return S_OK;
            }
        ).Get(),
        &token
    );
}

template<class Controller, class Output>
static HRESULT get_web(
    Controller&& controller,
    Output&& output
) {
    ICoreWebView2** result = output;

    HRESULT hr =
        controller->get_CoreWebView2(result);

    if (SUCCEEDED(hr) && result && *result) {
        HWND host = nullptr;
        controller->get_ParentWindow(&host);

        attach(*result, host);
        swvd_attach(*result);
    }

    return hr;
}

}
