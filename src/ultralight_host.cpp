// This executable is built against the separately downloaded AppCore 2 SDK.
#include <AppCore/App.h>
#include <AppCore/Window.h>
#if __has_include(<Ultralight/Ultralight.h>)
#include <Ultralight/Ultralight.h>
#endif
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <string>
#include "engine_protocol.h"

namespace ul=ultralight;
class Host final : public ul::WindowListener, public ul::ViewListener {
    ul::RefPtr<ul::App> app;
    ul::RefPtr<ul::Window> window;
    ul::RefPtr<ul::Panel> panel;
    HWND handle=nullptr;
    std::wstring pending;

    bool swvConserve=false;
    bool swvPurged=false;
    static constexpr UINT_PTR swvPurgeTimer=0x53574132;
    static LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR ptr) {
        auto self=reinterpret_cast<Host*>(ptr);

        if(msg==WM_APP+155) {
            self->swvConserve=wp!=0;

            KillTimer(w,swvPurgeTimer);

            if(self->swvConserve&&
               !IsWindowVisible(w)&&
               !self->swvPurged)
                SetTimer(w,swvPurgeTimer,5000,nullptr);

            return 0;
        }

        if(msg==WM_SHOWWINDOW) {
            KillTimer(w,swvPurgeTimer);

            if(wp) {
                self->swvPurged=false;
            } else if(self->swvConserve&&
                      !self->swvPurged) {
                SetTimer(w,swvPurgeTimer,5000,nullptr);
            }
        }

        if(msg==WM_TIMER&&wp==swvPurgeTimer) {
            KillTimer(w,swvPurgeTimer);

            if(self->swvConserve&&
               !self->swvPurged&&
               !IsWindowVisible(w)&&
               self->app&&
               self->app->renderer()) {

                self->app->renderer()->PurgeMemory();
                self->swvPurged=true;
            }

            return 0;
        }

        if(msg==WM_NCDESTROY)
            KillTimer(w,swvPurgeTimer);
        if(msg==WM_COPYDATA) {
            auto data=reinterpret_cast<const COPYDATASTRUCT*>(lp);
            if(!GetParent(w)||GetParent(w)!=reinterpret_cast<HWND>(wp)||!data||
               data->dwData!=SWV_UL_DATA||!data->lpData||data->cbData<4||
               data->cbData>262144||data->cbData%2)return FALSE;
            auto p=static_cast<const wchar_t*>(data->lpData);
            auto n=data->cbData/sizeof(wchar_t);
            if(p[n-1]||wcsnlen_s(p,n)!=n-1||
                (_wcsnicmp(p,L"https://",8)&&_wcsnicmp(p,L"http://",7)))return FALSE;
            self->pending.assign(p,n-1);
            return PostMessageW(w,SWV_UL_LOAD,0,0);
        }
        if(msg==SWV_UL_LOAD&&!self->pending.empty()) {
            std::wstring url;
            url.swap(self->pending);
            self->panel->view()->LoadURL(ul::String(
                reinterpret_cast<const ul::Char16*>(url.data()),url.size()));
            self->panel->Focus();
            return 0;
        }
        if(msg==SWV_UL_NAV) {
            auto view=self->panel->view();
            switch(wp) {
                case 1:view->GoBack();break;
                case 2:view->GoForward();break;
                case 3:view->Reload();break;
                case 4:SetFocus(w);self->panel->Focus();break;
            }
            return 0;
        }
        if(msg==WM_NCDESTROY) {
            RemovePropW(w,SWV_UL_READY);
            RemoveWindowSubclass(w,proc,1);
        }
        return DefSubclassProc(w,msg,wp,lp);
    }
public:
    void OnChangeURL(ul::View*,const ul::String& url) override {
        auto u=url.utf16();
        std::wstring text(reinterpret_cast<const wchar_t*>(u.data()),u.length());
        SetWindowTextW(handle,text.c_str());
        if(HWND owner=GetParent(handle))PostMessageW(owner,SWV_UL_URL,(WPARAM)handle,0);
    }
    void OnClose(ul::Window*) override {app->Quit();}
    int run() {
        ul::Settings settings;
        settings.developer_name="Bitlynx";
        settings.app_name="Search WV Ultralight";
        app=ul::App::Create(settings);
        if(!app)return 11;
        window=ul::Window::Create(app->main_monitor(),960,640,false,
            ul::WindowFlags::Titled|ul::WindowFlags::Hidden);
        if(!window)return 12;
        window->set_listener(this);
        handle=static_cast<HWND>(window->native_handle());
        panel=window->AddPanel();
        if(!handle||!panel)return 13;
        panel->view()->set_view_listener(this);
        if(!SetWindowSubclass(handle,proc,1,reinterpret_cast<DWORD_PTR>(this))||
           !SetPropW(handle,SWV_UL_READY,(HANDLE)1))return 14;
        app->Run();
        return 0;
    }
};
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {Host host;return host.run();}
