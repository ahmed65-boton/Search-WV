#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl.h>
#include <WebView2.h>

#include <string>
#include <vector>
#include <algorithm>

using std::min;
using std::max;

#include <gdiplus.h>
#include "swv_downloads.hpp"

#pragma comment(lib,"gdiplus.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")

namespace swvd {

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Callback;

using Operation =
    ComPtr<ICoreWebView2DownloadOperation>;

static std::vector<Operation> downloads;

static HWND popup = nullptr;
static HWND browser = nullptr;

static HFONT heading = nullptr;
static HFONT normal = nullptr;
static HFONT swvSmallFont = nullptr;

static int offset = 0;
static int hovered = -1;

static std::wstring notice;
static ULONGLONG noticeTime = 0;

struct Button {
    RECT bounds{};
    int action = 0;
    Operation op;
};

static std::vector<Button> buttons;
static Operation pressed;
static int pressedAction = -1;

#include "swv_download_icons.inc"

struct Theme {
    COLORREF bg,card,hover,border;
    COLORREF text,muted,accent,danger;
};

static Theme colors() {
    DWORD mode = 0;
    DWORD n = sizeof(mode);

    RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Search WV",
        L"Theme",
        RRF_RT_REG_DWORD,
        nullptr,&mode,&n
    );

    DWORD light = 1;
    n = sizeof(light);

    RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",
        RRF_RT_REG_DWORD,
        nullptr,&light,&n
    );

    if (mode==2 || (mode==0 && !light))
        return {
            RGB(13,20,23),
            RGB(24,35,38),
            RGB(35,53,56),
            RGB(45,63,67),
            RGB(235,242,242),
            RGB(146,167,171),
            RGB(105,210,180),
            RGB(240,123,125)
        };

    return {
        RGB(250,252,252),
        RGB(235,242,242),
        RGB(218,232,232),
        RGB(207,221,221),
        RGB(24,37,39),
        RGB(83,106,109),
        RGB(18,132,107),
        RGB(190,55,60)
    };
}

static int S(int value) {
    UINT dpi = browser
        ? GetDpiForWindow(browser)
        : 96;

    return MulDiv(value,dpi?dpi:96,96);
}

static HFONT font(int size,int weight) {
    return CreateFontW(
        -S(size),0,0,0,weight,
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
    HDC dc,
    RECT r,
    COLORREF background,
    COLORREF outline,
    int radius
) {
    HBRUSH brush =
        CreateSolidBrush(background);

    HPEN pen =
        CreatePen(PS_SOLID,1,outline);

    auto previousBrush =
        SelectObject(dc,brush);

    auto previousPen =
        SelectObject(dc,pen);

    RoundRect(
        dc,r.left,r.top,
        r.right,r.bottom,
        radius,radius
    );

    SelectObject(dc,previousBrush);
    SelectObject(dc,previousPen);

    DeleteObject(brush);
    DeleteObject(pen);
}

static void text(
    HDC dc,RECT r,
    const std::wstring& value,
    HFONT face,
    COLORREF color,
    UINT flags = DT_LEFT|DT_VCENTER|
                 DT_SINGLELINE|DT_END_ELLIPSIS
) {
    auto old = SelectObject(dc,face);

    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,color);

    DrawTextW(
        dc,value.c_str(),-1,&r,
        flags|DT_NOPREFIX
    );

    SelectObject(dc,old);
}

static std::wstring bytes(INT64 value) {
    wchar_t result[64]{};

    if (value < 0)
        return L"Unknown";

    if (value >= 1073741824LL)
        swprintf_s(
            result,L"%.2f GB",
            value/1073741824.0
        );
    else if (value >= 1048576)
        swprintf_s(
            result,L"%.1f MB",
            value/1048576.0
        );
    else if (value >= 1024)
        swprintf_s(
            result,L"%.1f KB",
            value/1024.0
        );
    else
        swprintf_s(
            result,L"%lld B",
            static_cast<long long>(value)
        );

    return result;
}

static std::wstring path_of(
    ICoreWebView2DownloadOperation* op
) {
    LPWSTR raw = nullptr;

    if (!op ||
        FAILED(op->get_ResultFilePath(&raw)))
        return {};

    std::wstring result =
        raw ? raw : L"";

    CoTaskMemFree(raw);

    return result;
}

static void status(const wchar_t* value) {
    notice = value;
    noticeTime = GetTickCount64()+3500;

    if (popup)
        InvalidateRect(popup,nullptr,FALSE);
}

static void add_button(
    HDC dc,
    RECT r,
    int action,
    const Operation& op,
    const Theme& p
) {
    int index = int(buttons.size());

    buttons.push_back({r,action,op});

    bool hover = hovered == index;

    bool down =
        pressed.Get() == op.Get() &&
        pressedAction == action;

    COLORREF background =
        down ? p.border :
        hover ? p.hover : p.card;

    box(dc,r,background,background,S(14));

    int size = S(18);

    icon(
        dc,action,
        (r.left+r.right-size)/2,
        (r.top+r.bottom-size)/2,
        size,
        action==2 ? p.danger :
        hover ? p.accent : p.text
    );
}

static void paint(HWND w) {
    PAINTSTRUCT ps{};
    HDC target = BeginPaint(w,&ps);

    RECT r{};
    GetClientRect(w,&r);

    int width = r.right;
    int height = r.bottom;

    HDC dc = CreateCompatibleDC(target);

    HBITMAP bitmap =
        CreateCompatibleBitmap(
            target,width,height
        );

    auto old = SelectObject(dc,bitmap);

    auto p = colors();

    HBRUSH background =
        CreateSolidBrush(p.bg);

    FillRect(dc,&r,background);
    DeleteObject(background);

    box(dc,r,p.bg,p.border,S(25));

    buttons.clear();

    icon(dc,5,S(19),S(19),S(22),p.accent);

    text(
        dc,
        {S(53),S(10),width-S(50),S(50)},
        L"Downloads",heading,p.text
    );

    icon(
        dc,2,width-S(37),
        S(20),S(17),p.muted
    );

    bool ticking=GetTickCount64()<noticeTime;
    int count = int(downloads.size());

    offset = std::clamp(
        offset,0,std::max(0,count-3)
    );

    if (!count) {
        int center = height/2;

        icon(
            dc,5,width/2-S(20),
            center-S(65),S(40),p.accent
        );

        text(
            dc,
            {
                S(20),center-S(15),
                width-S(20),center+S(20)
            },
            L"No downloads yet",
            normal,p.text,
            DT_CENTER|DT_VCENTER|DT_SINGLELINE
        );

        text(
            dc,
            {
                S(20),center+S(18),
                width-S(20),center+S(48)
            },
            L"Downloads from this session appear here.",
            swvSmallFont,p.muted,
            DT_CENTER|DT_VCENTER|DT_SINGLELINE
        );
    }

    int y = S(58);

    for (
        int i=offset;
        i<count && i<offset+3;
        ++i
    ) {
        auto op = downloads[i];

        if (!op) continue;

        COREWEBVIEW2_DOWNLOAD_STATE state{};

        if (FAILED(op->get_State(&state)))
            continue;

        COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON reason{};
        op->get_InterruptReason(&reason);

        BOOL resumable = FALSE;
        op->get_CanResume(&resumable);

        INT64 received = 0;
        INT64 total = -1;

        op->get_BytesReceived(&received);
        op->get_TotalBytesToReceive(&total);

        bool running =
            state ==
            COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS;

        ticking=ticking||running;
        bool done =
            state ==
            COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED;

        bool paused =
            state ==
            COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED &&
            reason ==
            COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_USER_PAUSED;

        bool canceled =
            state ==
            COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED &&
            reason ==
            COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_USER_CANCELED;

        std::wstring path = path_of(op.Get());

        size_t slash =
            path.find_last_of(L"\\/");

        std::wstring name =
            slash==std::wstring::npos
            ? path : path.substr(slash+1);

        if (name.empty())
            name = L"Download";

        RECT card{
            S(13),y,
            width-S(13),y+S(106)
        };

        box(
            dc,card,p.card,p.border,S(20)
        );

        int symbol =
            done ? 6 :
            paused ? 0 :
            canceled ? 2 :
            running ? 5 : 7;

        COLORREF tint =
            done || running ? p.accent :
            paused ? p.muted : p.danger;

        RECT badge{
            S(24),y+S(12),
            S(62),y+S(50)
        };

        box(dc,badge,p.bg,p.bg,S(16));

        icon(
            dc,symbol,
            S(33),y+S(21),
            S(20),tint
        );

        text(
            dc,
            {
                S(73),y+S(8),
                width-S(24),y+S(34)
            },
            name,normal,p.text
        );

        std::wstring stateText =
            done ? L"Completed" :
            paused ? L"Paused" :
            canceled ? L"Canceled" :
            running ? L"Downloading" :
            L"Interrupted";

        double progress = 0;

        if (done)
            progress = 1.0;
        else if (total>0)
            progress = std::clamp(
                double(received)/double(total),
                0.0,1.0
            );

        if (total>0 && !done && !canceled) {
            stateText += L"   ";
            stateText += std::to_wstring(
                int(progress*100)
            );
            stateText += L"%";
        }

        text(
            dc,
            {
                S(73),y+S(32),
                width-S(25),y+S(53)
            },
            stateText,swvSmallFont,tint
        );

        RECT track{
            S(25),y+S(57),
            width-S(25),y+S(62)
        };

        box(dc,track,p.border,p.border,S(5));

        if (progress>0) {
            track.right = track.left +
                LONG(
                    (track.right-track.left)*
                    progress
                );

            if (track.right>track.left+1)
                box(dc,track,tint,tint,S(5));
        }

        std::wstring amount = bytes(received);

        if (total>0 && !done)
            amount += L" / "+bytes(total);

        text(
            dc,
            {
                S(25),y+S(67),
                width-S(110),y+S(101)
            },
            amount,swvSmallFont,p.muted
        );

        RECT left{
            width-S(96),y+S(67),
            width-S(63),y+S(100)
        };

        RECT right{
            width-S(59),y+S(67),
            width-S(26),y+S(100)
        };

        if (running) {
            add_button(dc,left,0,op,p);
            add_button(dc,right,2,op,p);
        }
        else if (done) {
            add_button(dc,left,3,op,p);
            add_button(dc,right,4,op,p);
        }
        else if (!canceled &&
                 (paused || resumable)) {

            if (resumable)
                add_button(dc,left,1,op,p);

            add_button(dc,right,2,op,p);
        }

        y += S(115);
    }

    if (count>3) {

        int trackHeight = S(334);

        int thumbHeight = std::max(
            S(22),trackHeight*3/count
        );

        int top = S(61)+
            (trackHeight-thumbHeight)*
            offset/(count-3);

        box(
            dc,
            {
                width-S(9),top,
                width-S(5),top+thumbHeight
            },
            p.muted,p.muted,S(5)
        );
    }

    std::wstring footer =
        std::to_wstring(count) +
        (count==1 ? L" download" : L" downloads");

    if (GetTickCount64()<noticeTime)
        footer = notice;
    else if (
        hovered>=0 &&
        hovered<int(buttons.size())
    ) {
        const wchar_t* names[] = {
            L"Pause download",
            L"Resume download",
            L"Cancel download",
            L"Open file",
            L"Show in folder"
        };

        footer = names[buttons[hovered].action];
    }

    text(
        dc,
        {
            S(20),height-S(55),
            width-S(146),height-S(15)
        },
        footer,swvSmallFont,p.muted
    );

    RECT folder{
        width-S(140),height-S(55),
        width-S(15),height-S(15)
    };

    box(dc,folder,p.card,p.border,S(15));

    icon(
        dc,4,
        folder.left+S(11),
        folder.top+S(11),
        S(18),p.accent
    );

    text(
        dc,
        {
            folder.left+S(35),
            folder.top,
            folder.right-S(5),
            folder.bottom
        },
        L"Open folder",swvSmallFont,p.text
    );

    BitBlt(
        target,0,0,
        width,height,dc,0,0,SRCCOPY
    );

    SelectObject(dc,old);
    DeleteObject(bitmap);
    DeleteDC(dc);

    EndPaint(w,&ps);
    // A state change or scroll will wake a stationary list.
    if(ticking)SetTimer(w,1,400,nullptr);
    else KillTimer(w,1);
}

extern "C" void view_downloads(void);
static void open_folder(){view_downloads();}

static void execute(
    const Operation& op,int action
) {
    if (!op) return;

    COREWEBVIEW2_DOWNLOAD_STATE state{};

    if (FAILED(op->get_State(&state))) {
        status(L"Download unavailable");
        return;
    }

    HRESULT result = E_FAIL;

    switch (action) {

    case 0:
        if (state ==
            COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS)
            result = op->Pause();

        break;

    case 1: {
        BOOL available = FALSE;
        op->get_CanResume(&available);

        if (!available) {
            status(L"Resume unavailable");
            return;
        }

        result = op->Resume();
        break;
    }

    case 2:
        if (state !=
            COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED)
            result = op->Cancel();

        break;

    case 3:
    case 4: {
        if (state !=
            COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED)
            return;

        std::wstring path = path_of(op.Get());

        DWORD attrs =
            GetFileAttributesW(path.c_str());

        if (
            attrs==INVALID_FILE_ATTRIBUTES ||
            (attrs&FILE_ATTRIBUTE_DIRECTORY)
        ) {
            status(L"File no longer exists");
            return;
        }

        if (action==4) {
            PIDLIST_ABSOLUTE item = nullptr;

            result = SHParseDisplayName(
                path.c_str(),
                nullptr,&item,0,nullptr
            );

            if (SUCCEEDED(result) && item) {
                result = SHOpenFolderAndSelectItems(
                    item,0,nullptr,0
                );
            }

            CoTaskMemFree(item);
        }
        else {
            SHELLEXECUTEINFOW info{};
            info.cbSize = sizeof(info);
            info.hwnd = browser;
            info.lpVerb = L"open";
            info.lpFile = path.c_str();
            info.nShow = SW_SHOWNORMAL;

            result = ShellExecuteExW(&info)
                ? S_OK : E_FAIL;
        }

        break;
    }
    }

    if (FAILED(result))
        status(L"Action unavailable");
    else
        noticeTime = 0;

    if (popup)
        InvalidateRect(popup,nullptr,FALSE);
}

static LRESULT CALLBACK proc(
    HWND w,UINT msg,
    WPARAM wp,LPARAM lp
) {
    switch (msg) {

    case WM_CREATE:
        heading = font(18,600);
        normal = font(14,500);
        swvSmallFont = font(12,400);


        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        paint(w);
        return 0;

    case WM_TIMER:
        InvalidateRect(w,nullptr,FALSE);
        return 0;

    case WM_MOUSEMOVE: {
        POINT pt{
            GET_X_LPARAM(lp),
            GET_Y_LPARAM(lp)
        };

        int hit = -1;

        for (int i=0;i<int(buttons.size());++i) {
            if (PtInRect(&buttons[i].bounds,pt)) {
                hit = i;
                break;
            }
        }

        if (hit!=hovered) {
            hovered = hit;
            InvalidateRect(w,nullptr,FALSE);
        }

        TRACKMOUSEEVENT track{
            sizeof(TRACKMOUSEEVENT),
            TME_LEAVE,w,0
        };

        TrackMouseEvent(&track);

        return 0;
    }

    case WM_MOUSELEAVE:
        hovered = -1;
        InvalidateRect(w,nullptr,FALSE);
        return 0;

    case WM_MOUSEWHEEL:
        offset = std::clamp(
            offset+
            (GET_WHEEL_DELTA_WPARAM(wp)<0?1:-1),
            0,
            std::max(0,int(downloads.size())-3)
        );

        hovered = -1;
        InvalidateRect(w,nullptr,FALSE);
        return 0;

    case WM_LBUTTONDOWN: {
        POINT pt{
            GET_X_LPARAM(lp),
            GET_Y_LPARAM(lp)
        };

        for (const auto& button:buttons) {
            if (PtInRect(&button.bounds,pt)) {
                pressed = button.op;
                pressedAction = button.action;

                SetCapture(w);
                InvalidateRect(w,nullptr,FALSE);
                break;
            }
        }

        return 0;
    }

    case WM_LBUTTONUP: {
        POINT pt{
            GET_X_LPARAM(lp),
            GET_Y_LPARAM(lp)
        };

        auto selected = pressed;
        int action = pressedAction;

        pressed.Reset();
        pressedAction = -1;

        if (GetCapture()==w)
            ReleaseCapture();

        if (selected) {
            bool valid = false;

            for (const auto& button:buttons) {
                if (
                    button.op.Get()==selected.Get() &&
                    button.action==action &&
                    PtInRect(&button.bounds,pt)
                ) {
                    valid = true;
                    break;
                }
            }

            if (valid)
                execute(selected,action);

            return 0;
        }

        RECT r{};
        GetClientRect(w,&r);

        RECT close{
            r.right-S(50),S(5),
            r.right-S(5),S(49)
        };

        RECT folder{
            r.right-S(140),r.bottom-S(55),
            r.right-S(15),r.bottom-S(15)
        };

        if (PtInRect(&close,pt))
            DestroyWindow(w);
        else if (PtInRect(&folder,pt))
            open_folder();

        return 0;
    }

    case WM_CAPTURECHANGED:
        pressed.Reset();
        pressedAction = -1;
        return 0;

    case WM_KEYDOWN:
        if (wp==VK_ESCAPE)
            DestroyWindow(w);

        return 0;

    case WM_ACTIVATE:
        if (LOWORD(wp)==WA_INACTIVE)
            PostMessageW(w,WM_CLOSE,0,0);

        return 0;

    case WM_CLOSE:
        DestroyWindow(w);
        return 0;

    case WM_DESTROY:
        KillTimer(w,1);

        buttons.clear();
        pressed.Reset();

        if (heading) DeleteObject(heading);
        if (normal) DeleteObject(normal);
        if (swvSmallFont) DeleteObject(swvSmallFont);

        heading = normal = swvSmallFont = nullptr;

        popup = nullptr;
        hovered = -1;
        return 0;
    }

    return DefWindowProcW(w,msg,wp,lp);
}

}

extern "C" void swvd_show(HWND owner) {
    using namespace swvd;

    if (popup && IsWindow(popup)) {
        DestroyWindow(popup);
        return;
    }

    if (!owner)
        owner = GetActiveWindow();

    if (!IsWindow(owner))
        return;

    browser = GetAncestor(owner,GA_ROOT);

    // Shared GDI+ lifetime is owned by the application.
    static ATOM atom = 0;

    if (!atom) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"SearchWV.DownloadManager";
        wc.lpfnWndProc = proc;
        wc.hCursor = LoadCursorW(nullptr,IDC_ARROW);
        wc.style = CS_DROPSHADOW;

        atom = RegisterClassExW(&wc);

        if (!atom &&
            GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)
            return;
    }

    offset = 0;
    noticeTime = 0;

    RECT bounds{};
    GetClientRect(browser,&bounds);

    POINT origin{};
    ClientToScreen(browser,&origin);

    int width = S(420);
    int height = S(470);

    int x = origin.x+bounds.right-width-S(14);
    int y = origin.y+S(88);

    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);

    GetMonitorInfoW(
        MonitorFromWindow(
            browser,MONITOR_DEFAULTTONEAREST
        ),
        &monitor
    );

    x = std::max(
        int(monitor.rcWork.left),
        std::min(x,int(monitor.rcWork.right)-width)
    );

    y = std::max(
        int(monitor.rcWork.top),
        std::min(y,int(monitor.rcWork.bottom)-height)
    );

    popup = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        L"SearchWV.DownloadManager",
        L"Downloads",
        WS_POPUP,
        x,y,width,height,
        browser,nullptr,
        GetModuleHandleW(nullptr),
        nullptr
    );

    if (!popup) return;

    HRGN region = CreateRoundRectRgn(
        0,0,width+1,height+1,
        S(25),S(25)
    );

    if (!SetWindowRgn(popup,region,TRUE))
        DeleteObject(region);

    ShowWindow(popup,SW_SHOW);
    SetActiveWindow(popup);
    SetFocus(popup);
    UpdateWindow(popup);
}

void swvd_attach(ICoreWebView2* web) {
    using namespace swvd;

    if (!web) return;

    ComPtr<ICoreWebView2_4> extended;

    if (FAILED(web->QueryInterface(
        IID_PPV_ARGS(extended.GetAddressOf())
    ))) return;

    EventRegistrationToken token{};

    extended->add_DownloadStarting(
        Callback<
            ICoreWebView2DownloadStartingEventHandler
        >(
            [](
                ICoreWebView2*,
                ICoreWebView2DownloadStartingEventArgs* args
            ) -> HRESULT {

                Operation op;

                if (FAILED(
                    args->get_DownloadOperation(
                        op.GetAddressOf()
                    )
                ) || !op) return S_OK;

                EventRegistrationToken changed{};
                op->add_StateChanged(
                    Callback<ICoreWebView2StateChangedEventHandler>(
                        [](ICoreWebView2DownloadOperation*,IUnknown*)->HRESULT {
                            if(popup)InvalidateRect(popup,nullptr,FALSE);
                            return S_OK;
                        }).Get(),&changed);
                downloads.insert(
                    downloads.begin(),op
                );

                args->put_Handled(TRUE);

                // Bound terminal entries, keeping active and resumable items.
                for(size_t i=downloads.size(); downloads.size()>100 && i>1;) {
                    auto& item=downloads[--i];
                    COREWEBVIEW2_DOWNLOAD_STATE state{};
                    BOOL resumable=FALSE;
                    if(FAILED(item->get_State(&state)))continue;
                    if(state==COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED ||
                       (state==COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED &&
                        SUCCEEDED(item->get_CanResume(&resumable)) && !resumable))
                        downloads.erase(downloads.begin()+i);
                }

                if (popup)
                    InvalidateRect(
                        popup,nullptr,FALSE
                    );

                return S_OK;
            }
        ).Get(),
        &token
    );
}
