#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>

#include <algorithm>
#include <vector>
#include <string>
#include <cwctype>

using std::min;
using std::max;

#include <gdiplus.h>
#include "swv_vault_ui.h"

#pragma comment(lib,"gdiplus.lib")
#pragma comment(lib,"comctl32.lib")

namespace swvp {

// GDI+ lifetime is owned by svg_init and svg_shutdown.
#include "swv_vault_icons.inc"

struct Palette {
    COLORREF bg,card,hover,border;
    COLORREF text,muted,accent,onAccent;
    COLORREF selected,danger;
};

static Palette palette() {
    DWORD mode = 0;
    DWORD size = sizeof(mode);

    RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Search WV",
        L"Theme",
        RRF_RT_REG_DWORD,
        nullptr,&mode,&size
    );

    DWORD light = 1;
    size = sizeof(light);

    RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",
        RRF_RT_REG_DWORD,
        nullptr,&light,&size
    );

    if (mode==2 || (mode==0 && !light))
        return {
            RGB(13,20,23),
            RGB(24,35,38),
            RGB(35,52,55),
            RGB(45,62,65),
            RGB(235,242,242),
            RGB(147,167,171),
            RGB(110,211,182),
            RGB(8,35,28),
            RGB(26,64,55),
            RGB(241,126,128)
        };

    return {
        RGB(250,252,252),
        RGB(235,242,242),
        RGB(220,233,233),
        RGB(204,220,220),
        RGB(23,37,39),
        RGB(83,104,108),
        RGB(18,132,108),
        RGB(255,255,255),
        RGB(208,239,230),
        RGB(187,49,54)
    };
}

static int S(HWND w,int n) {
    UINT dpi = w ? GetDpiForWindow(w) : 96;
    return MulDiv(n,dpi?dpi:96,96);
}

static HFONT makeFont(
    HWND w,int n,int weight
) {
    return CreateFontW(
        -S(w,n),0,0,0,weight,
        FALSE,FALSE,FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY,
        DEFAULT_PITCH,
        L"Segoe UI"
    );
}

static void box(
    HDC dc,RECT r,
    COLORREF bg,COLORREF edge,
    int radius
) {
    HBRUSH brush=CreateSolidBrush(bg);
    HPEN pen=CreatePen(PS_SOLID,1,edge);

    auto oldBrush=SelectObject(dc,brush);
    auto oldPen=SelectObject(dc,pen);

    RoundRect(
        dc,r.left,r.top,
        r.right,r.bottom,
        radius,radius
    );

    SelectObject(dc,oldBrush);
    SelectObject(dc,oldPen);

    DeleteObject(brush);
    DeleteObject(pen);
}

static void label(
    HDC dc,RECT r,
    const std::wstring& value,
    HFONT face,COLORREF tint,
    UINT flags = DT_LEFT|DT_VCENTER|
        DT_SINGLELINE|DT_END_ELLIPSIS
) {
    auto old=SelectObject(dc,face);

    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,tint);

    DrawTextW(
        dc,value.c_str(),-1,
        &r,flags|DT_NOPREFIX
    );

    SelectObject(dc,old);
}

static void roundWindow(HWND w,int radius) {
    RECT r{};
    GetWindowRect(w,&r);

    HRGN region=CreateRoundRectRgn(
        0,0,
        r.right-r.left+1,
        r.bottom-r.top+1,
        radius,radius
    );

    if (!SetWindowRgn(w,region,TRUE))
        DeleteObject(region);
}

static std::wstring lower(
    std::wstring value
) {
    for (auto& ch:value)
        ch=static_cast<wchar_t>(towlower(ch));

    return value;
}

struct Popup {
    HWND window=nullptr;
    HWND owner=nullptr;

    std::wstring title;
    std::wstring body;
    std::wstring accept=L"Save";
    std::wstring decline=L"Not now";

    std::vector<std::wstring> accounts;
    std::vector<UINT> commands;

    bool picker=false;
    bool confirm=false;
    bool destructive=false;
    bool finished=false;

    int selected=0;
    int offset=0;
    int visible=0;
    int hover=-1;
    int keyboard=0;
    int pressed=-1;

    UINT result=0;

    RECT yes{};
    RECT no{};
    RECT close{};

    HFONT titleFont=nullptr;
    HFONT bodyFont=nullptr;
    HFONT detailFont=nullptr;

    ~Popup() {
        if (titleFont) DeleteObject(titleFont);
        if (bodyFont) DeleteObject(bodyFont);
        if (detailFont) DeleteObject(detailFont);
    }
};

static void finish(Popup* p,UINT result) {
    if (p->finished) return;

    p->finished=true;
    p->result=result;

    if (IsWindow(p->window))
        DestroyWindow(p->window);
}

static int hit(
    HWND w,Popup* p,POINT point
) {
    if (PtInRect(&p->close,point))
        return 3;

    if (p->picker) {
        int top=S(w,57);
        int row=S(w,52);

        if (
            point.y>=top &&
            point.y<top+p->visible*row
        ) {
            int index=p->offset+
                (point.y-top)/row;

            if (index<int(p->accounts.size()))
                return 100+index;
        }
    }
    else {
        if (PtInRect(&p->yes,point))
            return 1;

        if (p->confirm &&
            PtInRect(&p->no,point))
            return 2;
    }

    return -1;
}

static void paint(HWND w,Popup* p) {
    PAINTSTRUCT ps{};
    HDC target=BeginPaint(w,&ps);

    RECT r{};
    GetClientRect(w,&r);

    int width=r.right;
    int height=r.bottom;

    HDC dc=CreateCompatibleDC(target);

    HBITMAP bmp=CreateCompatibleBitmap(
        target,width,height
    );

    auto old=SelectObject(dc,bmp);
    auto c=palette();

    HBRUSH brush=CreateSolidBrush(c.bg);
    FillRect(dc,&r,brush);
    DeleteObject(brush);

    box(dc,r,c.bg,c.border,S(w,26));

    vaultIcon(
        dc,p->destructive?6:0,
        S(w,19),S(w,18),S(w,22),
        p->destructive?c.danger:c.accent
    );

    label(
        dc,
        {
            S(w,52),S(w,9),
            width-S(w,50),S(w,49)
        },
        p->title,
        p->picker?p->bodyFont:p->titleFont,
        c.text
    );

    p->close={
        width-S(w,44),S(w,12),
        width-S(w,12),S(w,44)
    };

    if (p->hover==3)
        box(dc,p->close,c.hover,c.hover,S(w,15));

    vaultIcon(
        dc,2,width-S(w,36),
        S(w,20),S(w,16),c.muted
    );

    if (p->picker) {

        int row=S(w,52);

        for (int i=0;i<p->visible;++i) {

            int index=p->offset+i;

            if (index>=int(p->accounts.size()))
                break;

            int y=S(w,57)+i*row;

            bool active=index==p->selected;

            RECT card{
                S(w,8),y,
                width-S(w,8),y+row-S(w,4)
            };

            if (active)
                box(
                    dc,card,
                    c.selected,c.selected,S(w,16)
                );

            RECT avatar{
                S(w,17),y+S(w,7),
                S(w,51),y+S(w,41)
            };

            box(
                dc,avatar,
                c.card,c.card,S(w,16)
            );

            vaultIcon(
                dc,1,S(w,24),y+S(w,14),
                S(w,20),c.accent
            );

            label(
                dc,
                {
                    S(w,62),y,
                    width-S(w,36),y+row-S(w,4)
                },
                p->accounts[index],
                p->bodyFont,c.text
            );

            vaultIcon(
                dc,3,width-S(w,31),
                y+S(w,16),S(w,16),
                active?c.accent:c.muted
            );
        }

        label(
            dc,
            {
                S(w,18),height-S(w,36),
                width-S(w,16),height-S(w,5)
            },
            L"Search WV password vault",
            p->detailFont,c.muted
        );
    }
    else {
        RECT card{
            S(w,16),S(w,58),
            width-S(w,16),height-S(w,77)
        };

        box(dc,card,c.card,c.card,S(w,19));

        label(
            dc,
            {
                S(w,30),S(w,72),
                width-S(w,30),height-S(w,86)
            },
            p->body,
            p->bodyFont,c.text,
            DT_LEFT|DT_TOP|DT_WORDBREAK|
            DT_END_ELLIPSIS
        );

        p->yes={
            width-S(w,145),height-S(w,59),
            width-S(w,17),height-S(w,17)
        };

        p->no={
            width-S(w,267),height-S(w,59),
            width-S(w,155),height-S(w,17)
        };

        if (p->confirm) {
            box(
                dc,p->no,
                p->hover==2?c.hover:c.card,
                p->keyboard==0?c.border:c.card,
                S(w,17)
            );

            label(
                dc,p->no,p->decline,
                p->bodyFont,c.text,
                DT_CENTER|DT_VCENTER|DT_SINGLELINE
            );
        }

        COLORREF actionColor=
            p->destructive?c.danger:c.accent;

        box(
            dc,p->yes,actionColor,
            p->keyboard==1?c.text:actionColor,
            S(w,17)
        );

        label(
            dc,p->yes,p->accept,
            p->bodyFont,
            p->destructive?
                RGB(20,15,15):c.onAccent,
            DT_CENTER|DT_VCENTER|DT_SINGLELINE
        );
    }

    BitBlt(
        target,0,0,width,height,
        dc,0,0,SRCCOPY
    );

    SelectObject(dc,old);
    DeleteObject(bmp);
    DeleteDC(dc);

    EndPaint(w,&ps);
}

static LRESULT CALLBACK popupProc(
    HWND w,UINT msg,
    WPARAM wp,LPARAM lp
) {
    auto* p=reinterpret_cast<Popup*>(
        GetWindowLongPtrW(w,GWLP_USERDATA)
    );

    if (msg==WM_NCCREATE) {
        auto* cs=reinterpret_cast<CREATESTRUCTW*>(lp);

        p=static_cast<Popup*>(
            cs->lpCreateParams
        );

        p->window=w;

        SetWindowLongPtrW(
            w,GWLP_USERDATA,
            reinterpret_cast<LONG_PTR>(p)
        );
    }

    if (!p)
        return DefWindowProcW(w,msg,wp,lp);

    switch (msg) {

    case WM_CREATE:
        p->titleFont=makeFont(w,18,600);
        p->bodyFont=makeFont(w,14,400);
        p->detailFont=makeFont(w,12,400);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        paint(w,p);
        return 0;

    case WM_MOUSEMOVE: {
        POINT point{
            GET_X_LPARAM(lp),
            GET_Y_LPARAM(lp)
        };

        int current=hit(w,p,point);

        if (current!=p->hover) {
            p->hover=current;

            if (current>=100)
                p->selected=current-100;

            InvalidateRect(w,nullptr,FALSE);
        }

        return 0;
    }

    case WM_LBUTTONDOWN: {
        POINT point{
            GET_X_LPARAM(lp),
            GET_Y_LPARAM(lp)
        };

        p->pressed=hit(w,p,point);
        SetCapture(w);
        return 0;
    }

    case WM_LBUTTONUP: {
        POINT point{
            GET_X_LPARAM(lp),
            GET_Y_LPARAM(lp)
        };

        int current=hit(w,p,point);
        int pressed=p->pressed;

        p->pressed=-1;
        ReleaseCapture();

        if (current!=pressed)
            return 0;

        if (current==1)
            finish(p,IDYES);
        else if (current==2 || current==3)
            finish(p,0);
        else if (
            current>=100 &&
            current-100<int(p->commands.size())
        )
            finish(p,p->commands[current-100]);

        return 0;
    }

    case WM_MOUSEWHEEL:
        if (p->picker) {
            p->offset=std::clamp(
                p->offset+
                (GET_WHEEL_DELTA_WPARAM(wp)<0?1:-1),
                0,
                std::max(
                    0,int(p->accounts.size())-
                    p->visible
                )
            );

            p->selected=p->offset;

            InvalidateRect(w,nullptr,FALSE);
        }

        return 0;

    case WM_KEYDOWN:
        if (wp==VK_ESCAPE) {
            finish(p,0);
        }
        else if (p->picker) {
            if (wp==VK_DOWN || wp==VK_UP) {

                p->selected=std::clamp(
                    p->selected+
                    (wp==VK_DOWN?1:-1),
                    0,int(p->commands.size())-1
                );

                if (p->selected<p->offset)
                    p->offset=p->selected;

                if (p->selected>=p->offset+p->visible)
                    p->offset=
                        p->selected-p->visible+1;

                InvalidateRect(w,nullptr,FALSE);
            }
            else if (wp==VK_RETURN) {
                finish(
                    p,p->commands[p->selected]
                );
            }
        }
        else if (wp==VK_TAB) {
            p->keyboard=1-p->keyboard;
            InvalidateRect(w,nullptr,FALSE);
        }
        else if (wp==VK_RETURN) {
            finish(
                p,
                !p->confirm || p->keyboard
                    ? IDYES : 0
            );
        }

        return 0;

    case WM_ACTIVATE:
        if (
            LOWORD(wp)==WA_INACTIVE &&
            !p->finished
        )
            PostMessageW(w,WM_CLOSE,0,0);

        return 0;

    case WM_CLOSE:
        finish(p,0);
        return 0;

    case WM_DESTROY:
        p->finished=true;
        return 0;
    }

    return DefWindowProcW(w,msg,wp,lp);
}

static UINT run(Popup& p,int x,int y) {

    if (!IsWindow(p.owner))
        p.owner=GetActiveWindow();

    if (!IsWindow(p.owner))
        return 0;

    static ATOM atom=0;

    if (!atom) {
        WNDCLASSEXW wc{};
        wc.cbSize=sizeof(wc);
        wc.hInstance=GetModuleHandleW(nullptr);
        wc.lpszClassName=L"SearchWV.VaultPopup";
        wc.lpfnWndProc=popupProc;
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        wc.style=CS_DROPSHADOW;

        atom=RegisterClassExW(&wc);

        if (!atom &&
            GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)
            return 0;
    }

    HWND browser=GetAncestor(
        p.owner,GA_ROOTOWNER
    );

    if (!browser)
        browser=p.owner;

    int width=S(browser,p.picker?350:410);

    int height=S(
        browser,
        p.picker?98+p.visible*52:285
    );

    if (!p.picker) {
        RECT r{};
        GetClientRect(browser,&r);

        POINT origin{};
        ClientToScreen(browser,&origin);

        x=origin.x+r.right-width-S(browser,14);
        y=origin.y+S(browser,88);
    }

    MONITORINFO monitor{};
    monitor.cbSize=sizeof(monitor);

    GetMonitorInfoW(
        MonitorFromWindow(
            browser,MONITOR_DEFAULTTONEAREST
        ),
        &monitor
    );

    if (p.picker &&
        y+height>monitor.rcWork.bottom)
        y-=height+S(browser,36);

    x=std::max(
        int(monitor.rcWork.left),
        std::min(
            x,int(monitor.rcWork.right)-width
        )
    );

    y=std::max(
        int(monitor.rcWork.top),
        std::min(
            y,int(monitor.rcWork.bottom)-height
        )
    );

    HWND w=CreateWindowExW(
        WS_EX_TOOLWINDOW,
        L"SearchWV.VaultPopup",
        L"Search WV",
        WS_POPUP,
        x,y,width,height,
        p.owner,nullptr,
        GetModuleHandleW(nullptr),
        &p
    );

    if (!w) return 0;

    roundWindow(w,S(w,26));

    ShowWindow(w,SW_SHOW);
    SetActiveWindow(w);
    SetFocus(w);
    UpdateWindow(w);

    MSG message{};

    while (!p.finished) {
        int result=GetMessageW(
            &message,nullptr,0,0
        );

        if (result<=0) {
            if (!result)
                PostQuitMessage(
                    int(message.wParam)
                );

            break;
        }

        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    if (IsWindow(w))
        DestroyWindow(w);

    return p.result;
}

static LRESULT CALLBACK buttonProc(
    HWND w,UINT msg,
    WPARAM wp,LPARAM lp,
    UINT_PTR id,DWORD_PTR
) {
    if (msg==WM_ERASEBKGND)
        return 1;

    if (msg==WM_MOUSEMOVE) {
        TRACKMOUSEEVENT tracking{
            sizeof(TRACKMOUSEEVENT),
            TME_LEAVE,w,0
        };

        TrackMouseEvent(&tracking);
        InvalidateRect(w,nullptr,FALSE);
    }

    if (
        msg==WM_MOUSELEAVE ||
        msg==WM_SETFOCUS ||
        msg==WM_KILLFOCUS ||
        msg==WM_ENABLE
    )
        InvalidateRect(w,nullptr,FALSE);

    if (msg==WM_PAINT) {

        PAINTSTRUCT ps{};
        HDC dc=BeginPaint(w,&ps);

        RECT r{};
        GetClientRect(w,&r);

        auto c=palette();

        POINT pt{};
        GetCursorPos(&pt);
        ScreenToClient(w,&pt);

        bool hover=PtInRect(&r,pt)!=FALSE;

        wchar_t buffer[512]{};
        GetWindowTextW(w,buffer,512);

        std::wstring value(buffer);
        auto name=lower(value);

        int symbol=3;

        if (name==L"save") symbol=5;
        else if (name==L"new") symbol=8;
        else if (
            name.find(L"delete")!=std::wstring::npos ||
            name.find(L"clear")!=std::wstring::npos ||
            name.find(L"remove")!=std::wstring::npos
        ) symbol=6;
        else if (
            name.find(L"show")!=std::wstring::npos ||
            name.find(L"hide")!=std::wstring::npos
        ) symbol=7;
        else if (name==L"close") symbol=2;

        bool primary=name==L"save";

        COLORREF bg=
            primary?c.accent:
            hover?c.hover:c.card;

        COLORREF fg=
            !IsWindowEnabled(w)?c.muted:
            primary?c.onAccent:
            symbol==6?c.danger:c.text;

        box(
            dc,r,bg,
            GetFocus()==w?c.accent:bg,
            S(w,15)
        );

        HFONT face=makeFont(w,13,500);

        RECT measured{};
        auto old=SelectObject(dc,face);

        DrawTextW(
            dc,value.c_str(),-1,
            &measured,
            DT_CALCRECT|DT_SINGLELINE|DT_NOPREFIX
        );

        SelectObject(dc,old);

        int iconSize=S(w,16);

        bool fits=
            measured.right+iconSize+S(w,22)
            <r.right;

        if (fits) {
            int start=std::max(
                S(w,6),
                int(
                    (r.right-measured.right-
                    iconSize-S(w,7))/2
                )
            );

            vaultIcon(
                dc,symbol,start,
                (r.bottom-iconSize)/2,
                iconSize,fg
            );

            r.left=start+iconSize+S(w,7);
        }

        r.right-=S(w,4);

        label(
            dc,r,value,face,fg,
            DT_SINGLELINE|DT_VCENTER|
            DT_END_ELLIPSIS|
            (fits?DT_LEFT:DT_CENTER)
        );

        DeleteObject(face);
        EndPaint(w,&ps);
        return 0;
    }

    if (msg==WM_NCDESTROY)
        RemoveWindowSubclass(w,buttonProc,id);

    return DefSubclassProc(w,msg,wp,lp);
}

static BOOL CALLBACK styleChild(
    HWND w,LPARAM
) {
    wchar_t cls[128]{};
    GetClassNameW(w,cls,128);

    bool button=_wcsicmp(cls,L"Button")==0;
    bool edit=_wcsicmp(cls,L"Edit")==0;
    bool list=_wcsicmp(cls,L"ListBox")==0;

    if (!button && !edit && !list)
        return TRUE;

    LONG_PTR style=
        GetWindowLongPtrW(w,GWL_STYLE);

    LONG_PTR ex=
        GetWindowLongPtrW(w,GWL_EXSTYLE);

    style&=~WS_BORDER;
    ex&=~(WS_EX_CLIENTEDGE|WS_EX_STATICEDGE);

    SetWindowLongPtrW(w,GWL_STYLE,style);
    SetWindowLongPtrW(w,GWL_EXSTYLE,ex);

    SetWindowPos(
        w,nullptr,0,0,0,0,
        SWP_FRAMECHANGED|SWP_NOMOVE|
        SWP_NOSIZE|SWP_NOZORDER|
        SWP_NOACTIVATE
    );

    if (button)
        SetWindowSubclass(w,buttonProc,874,0);

    if (edit)
        SendMessageW(
            w,EM_SETMARGINS,
            EC_LEFTMARGIN|EC_RIGHTMARGIN,
            MAKELPARAM(S(w,10),S(w,10))
        );

    roundWindow(w,S(w,list?19:15));

    InvalidateRect(w,nullptr,TRUE);

    return TRUE;
}

static LRESULT CALLBACK managerProc(
    HWND w,UINT msg,
    WPARAM wp,LPARAM lp,
    UINT_PTR id,DWORD_PTR
) {
    if (msg==WM_APP+187) {
        EnumChildWindows(w,styleChild,0);
        roundWindow(w,S(w,26));
        return 0;
    }

    if (msg==WM_KEYDOWN && wp==VK_ESCAPE) {
        PostMessageW(w,WM_CLOSE,0,0);
        return 0;
    }

    if (msg==WM_NCDESTROY)
        RemoveWindowSubclass(w,managerProc,id);

    return DefSubclassProc(w,msg,wp,lp);
}

}

extern "C" int swvp_dialog(
    HWND owner,
    LPCWSTR message,
    LPCWSTR title,
    UINT flags
) {
    swvp::Popup p;

    p.owner=owner;
    p.title=title?title:L"Search WV";
    p.body=message?message:L"";

    UINT type=flags&MB_TYPEMASK;

    p.confirm=
        type==MB_YESNO ||
        type==MB_YESNOCANCEL ||
        type==MB_OKCANCEL;

    auto content=swvp::lower(
        p.title+L" "+p.body
    );

    if(p.title==L"Save a login?"||p.title==L"Update a login?"){
        p.accept=L"Open vault";p.decline=L"Not now";
    }
    else if(p.title==L"Import passwords"){
        p.accept=L"Import";p.decline=L"Cancel";
    }
    else if (p.confirm &&
        content.find(L"update")!=std::wstring::npos &&
        content.find(L"password")!=std::wstring::npos) {
        p.title=L"Update password?";
        p.accept=L"Update";
    }
    else if (p.confirm &&
        content.find(L"save this password")!=
            std::wstring::npos) {
        p.title=L"Save password?";
        p.accept=L"Save";
    }
    else if (p.confirm &&
        (
            content.find(L"clear")!=std::wstring::npos ||
            content.find(L"delete")!=std::wstring::npos ||
            content.find(L"remove")!=std::wstring::npos
        )) {
        p.title=L"Confirm removal";
        p.accept=L"Remove";
        p.decline=L"Cancel";
        p.destructive=true;
    }
    else {
        p.accept=p.confirm?L"Continue":L"Done";
        p.decline=L"Cancel";
    }

    UINT result=swvp::run(p,0,0);

    if (type==MB_OK)
        return IDOK;

    if (type==MB_OKCANCEL)
        return result==IDYES?IDOK:IDCANCEL;

    if (type==MB_YESNOCANCEL)
        return result==IDYES?IDYES:IDCANCEL;

    return result==IDYES?IDYES:IDNO;
}

extern "C" UINT WINAPI swvp_picker(
    HMENU menu,UINT,
    int x,int y,
    HWND owner,LPTPMPARAMS
) {
    swvp::Popup p;
    p.owner=owner;
    p.picker=true;
    p.title=L"Saved passwords";

    int count=GetMenuItemCount(menu);

    for (int i=0;i<count;++i) {

        wchar_t buffer[1024]{};

        GetMenuStringW(
            menu,i,buffer,1024,MF_BYPOSITION
        );

        UINT id=GetMenuItemID(menu,i);
        UINT state=GetMenuState(
            menu,i,MF_BYPOSITION
        );

        std::wstring value(buffer);

        if (state&MF_SEPARATOR)
            continue;

        if (state&(MF_DISABLED|MF_GRAYED)) {
            if (!value.empty())
                p.title=value;

            continue;
        }

        if (id==0 || id==UINT(-1))
            continue;

        size_t position=0;

        while (
            (position=value.find(
                L"&&",position
            ))!=std::wstring::npos
        ) {
            value.replace(position,2,L"&");
            ++position;
        }

        p.accounts.push_back(value);
        p.commands.push_back(id);
    }

    if (p.accounts.empty())
        return 0;

    p.visible=std::min(
        6,int(p.accounts.size())
    );

    return swvp::run(p,x,y);
}

extern "C" HWND WINAPI swvp_create(
    DWORD exStyle,
    LPCWSTR className,
    LPCWSTR title,
    DWORD style,
    int x,int y,
    int width,int height,
    HWND parent,
    HMENU menu,
    HINSTANCE instance,
    LPVOID parameter
) {
    bool manager=
        !(style&WS_CHILD) &&
        title &&
        swvp::lower(title).find(
            L"password"
        )!=std::wstring::npos;

    if (manager) {

        style&=~(
            WS_CAPTION|
            WS_THICKFRAME|
            WS_SYSMENU|
            WS_MINIMIZEBOX|
            WS_MAXIMIZEBOX|
            WS_BORDER|
            WS_DLGFRAME
        );

        style|=WS_POPUP|WS_CLIPCHILDREN;

        exStyle&=~(
            WS_EX_CLIENTEDGE|
            WS_EX_APPWINDOW|
            WS_EX_WINDOWEDGE|
            WS_EX_DLGMODALFRAME
        );

        exStyle|=WS_EX_TOOLWINDOW;

        if (IsWindow(parent) &&
            width>0 && height>0) {

            RECT r{};
            GetClientRect(parent,&r);

            POINT origin{};
            ClientToScreen(parent,&origin);

            x=origin.x+std::max(
                0,int(r.right)-width-
                swvp::S(parent,15)
            );

            y=origin.y+swvp::S(parent,88);

            MONITORINFO monitor{};
            monitor.cbSize=sizeof(monitor);

            GetMonitorInfoW(
                MonitorFromWindow(
                    parent,MONITOR_DEFAULTTONEAREST
                ),
                &monitor
            );

            y=std::max(
                int(monitor.rcWork.top),
                std::min(
                    y,int(monitor.rcWork.bottom)-height
                )
            );
        }
    }

    HWND w=CreateWindowExW(
        exStyle,className,title,style,
        x,y,width,height,
        parent,menu,instance,parameter
    );

    if (w && manager) {
        SetWindowSubclass(
            w,swvp::managerProc,875,0
        );

        PostMessageW(w,WM_APP+187,0,0);
    }

    return w;
}
