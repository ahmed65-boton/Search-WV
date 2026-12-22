# Search WV - source patch and Release build. Run with the browser closed.
param([string]$ProjectRoot='F:\Search WV')
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath $ProjectRoot).Path
$utf=[Text.UTF8Encoding]::new($false)
$payload=[ordered]@{}
$before=@{}
function Get-SearchWVTextHash([string]$content){
    $h=[Security.Cryptography.SHA256]::Create()
    try {
        $canonical=$content.Replace("`r`n","`n").TrimEnd()
        return ([BitConverter]::ToString($h.ComputeHash($utf.GetBytes($canonical)))).Replace('-','')
    } finally { $h.Dispose() }
}
$before['src/app.c']='CD96FDFDE889386420D4C11114BFDC17A22D4109B271F3C97101F2F4318B52C9'
$payload['src/app.c']=@'
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
void swvd_show(HWND owner);
#include <windowsx.h>
#include <objbase.h>
#include <commctrl.h>
#include <stdint.h>
#include <stdlib.h>
#include <wchar.h>
#include "goose_search.h"
#include "resource.h"
#include "ui.h"

typedef struct {
    COLORREF bg, title, toolbar, field, card, border;
    COLORREF text, muted, accent, selected, hover;
} Palette;

static HWND window, address;
static HWND newSearch;
static RECT newField;
static HFONT bodyFont, titleFont, headingFont;
static HBRUSH fieldBrush;
static HICON appIcon;
static Palette c;
static RECT hit[A_COUNT], field, panel;
static int dpi = 96;
static int theme = 0;
static int provider = 0;
static int hot = A_NONE, pressed = A_NONE;
static BOOL settings = FALSE;
static wchar_t folder[4096];

#define MAX_TABS 32
#define TAB_PICK 1000
#define TAB_CLOSE 2000

typedef struct {
    int id;
    wchar_t title[128];
    BOOL blank;
} TabModel;

static TabModel tabs[MAX_TABS];
static RECT tabRect[MAX_TABS];
static RECT tabCloseRect[MAX_TABS];

static int tabCount=1;
static int activeTab=0;
static int firstTab=0;
static int nextTabId=2;

static void tab_select(int index);
static void tab_remove(int index);
static int tab_add_model(void);

static int S(int n) {
    return MulDiv(n, dpi, 96);
}

static RECT R(int x, int y, int w, int h) {
    RECT r = { x, y, x + w, y + h };
    return r;
}

static void load_preferences(void) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Search WV",
        0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return;

    DWORD value = 0, bytes = sizeof(value);

    if (RegQueryValueExW(key, L"Theme", NULL, NULL,
        (BYTE*)&value, &bytes) == ERROR_SUCCESS && value <= 2)
        theme = value;

    value = 0;
    bytes = sizeof(value);

    if (RegQueryValueExW(key, L"SearchEngine", NULL, NULL,
        (BYTE*)&value, &bytes) == ERROR_SUCCESS && value <= 1)
        provider = value;

    bytes = sizeof(folder);
    DWORD type = 0;

    if (RegQueryValueExW(key, L"DownloadFolder", NULL, &type,
        (BYTE*)folder, &bytes) != ERROR_SUCCESS || type != REG_SZ)
        folder[0] = 0;

    folder[4095] = 0;
    RegCloseKey(key);
}

static void save_preferences(void) {
    HKEY key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Search WV",
        0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS)
        return;

    DWORD a = theme, b = provider;

    RegSetValueExW(key, L"Theme", 0, REG_DWORD,
        (BYTE*)&a, sizeof(a));

    RegSetValueExW(key, L"SearchEngine", 0, REG_DWORD,
        (BYTE*)&b, sizeof(b));

    RegSetValueExW(key, L"DownloadFolder", 0, REG_SZ,
        (BYTE*)folder, (DWORD)((wcslen(folder) + 1) * sizeof(wchar_t)));

    RegCloseKey(key);
}

static BOOL is_dark(void) {
    if (theme == 1) return FALSE;
    if (theme == 2) return TRUE;

    DWORD light = 1, size = sizeof(light);

    RegGetValueW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &size);

    return !light;
}

static void apply_theme(void) {
    if (is_dark()) {
        c = (Palette){
            RGB(12,17,20), RGB(12,17,20), RGB(17,25,28),
            RGB(25,34,38), RGB(20,29,33), RGB(39,49,54),
            RGB(220,230,232), RGB(133,151,156), RGB(134,187,175),
            RGB(31,57,54), RGB(36,48,53)
        };
    } else {
        c = (Palette){
            RGB(245,247,248), RGB(250,252,252), RGB(240,244,245),
            RGB(255,255,255), RGB(255,255,255), RGB(216,224,226),
            RGB(27,39,43), RGB(100,117,123), RGB(35,117,102),
            RGB(218,239,232), RGB(225,234,236)
        };
    }

    if (fieldBrush) DeleteObject(fieldBrush);
    fieldBrush = CreateSolidBrush(c.field);

    if (window) InvalidateRect(window, NULL, FALSE);
    if (address) InvalidateRect(address, NULL, TRUE);
    if (newSearch) InvalidateRect(newSearch,NULL,TRUE);
}

static void fonts(void) {
    if (bodyFont) DeleteObject(bodyFont);
    if (titleFont) DeleteObject(titleFont);
    if (headingFont) DeleteObject(headingFont);

    bodyFont = CreateFontW(-S(14), 0,0,0,FW_NORMAL,
        0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");

    titleFont = CreateFontW(-S(15), 0,0,0,FW_SEMIBOLD,
        0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");

    headingFont = CreateFontW(-S(27), 0,0,0,FW_SEMIBOLD,
        0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");

    if (address) SendMessageW(address, WM_SETFONT, (WPARAM)bodyFont, TRUE);
    if (newSearch) SendMessageW(newSearch,WM_SETFONT,(WPARAM)bodyFont,TRUE);
}

static void fill(HDC dc, RECT r, COLORREF color) {
    HBRUSH b = CreateSolidBrush(color);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

static void rounded(HDC dc, RECT r, COLORREF bg, COLORREF edge, int radius) {
    HBRUSH b = CreateSolidBrush(bg);
    HPEN p = CreatePen(PS_SOLID, 1, edge);
    HGDIOBJ oldB = SelectObject(dc, b);
    HGDIOBJ oldP = SelectObject(dc, p);

    RoundRect(dc, r.left, r.top, r.right, r.bottom, S(radius), S(radius));

    SelectObject(dc, oldB);
    SelectObject(dc, oldP);
    DeleteObject(b);
    DeleteObject(p);
}

static void text(HDC dc, RECT r, const wchar_t *value,
    HFONT font, COLORREF color, UINT align) {

    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);

    DrawTextW(dc, value, -1, &r,
        DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX |
        DT_END_ELLIPSIS | align);

    SelectObject(dc, old);
}

static void cue(void) {
    if (address) SendMessageW(address, EM_SETCUEBANNER, TRUE,
        (LPARAM)(provider ? L"Search DuckDuckGo or enter a URL" :
                          L"Search Google or enter a URL"));

    if(newSearch)
        SendMessageW(newSearch,EM_SETCUEBANNER,TRUE,
            (LPARAM)(provider?L"Search with DuckDuckGo":L"Search with Google"));
}

static void layout_tabs(int width) {
    ZeroMemory(tabRect,sizeof(tabRect));
    ZeroMemory(tabCloseRect,sizeof(tabCloseRect));

    int left=S(153);
    int available=width-S(138)-S(44)-left-S(34);

    if(available<S(65))available=S(65);

    int slots=available/S(95);
    if(slots<1)slots=1;
    if(slots>tabCount)slots=tabCount;

    if(activeTab<firstTab)firstTab=activeTab;
    if(activeTab>=firstTab+slots)
        firstTab=activeTab-slots+1;

    if(firstTab>tabCount-slots)firstTab=tabCount-slots;
    if(firstTab<0)firstTab=0;

    int tabWidth=available/slots;
    if(tabWidth>S(190))tabWidth=S(190);

    int x=left;

    for(int i=firstTab;i<tabCount && i<firstTab+slots;++i) {
        tabRect[i]=R(x,S(4),tabWidth-S(3),S(29));
        tabCloseRect[i]=R(x+tabWidth-S(30),S(8),S(23),S(21));

        x+=tabWidth;
    }

    hit[A_NEW_TAB]=R(x+S(3),S(4),S(30),S(29));
}

static void layout(void) {
    if (!window) return;

    RECT r;
    GetClientRect(window, &r);
    int w = r.right;
    int h = r.bottom;

    ZeroMemory(hit, sizeof(hit));
    layout_tabs(w);

    for (int i = 0; i < 3; ++i)
        hit[A_MINIMIZE + i] =
            R(w - S(138) + i*S(46), 0, S(46), S(36));

    hit[A_BACK] = R(S(8), S(43), S(37), S(35));
    hit[A_FORWARD] = R(S(45), S(43), S(37), S(35));
    hit[A_RELOAD] = R(S(82), S(43), S(37), S(35));
    hit[A_HOME] = R(S(119), S(43), S(37), S(35));

    hit[A_DOWNLOAD] = R(w-S(86), S(43), S(37), S(35));
    hit[A_SETTINGS] = R(w-S(43), S(43), S(37), S(35));

    field = R(S(168), S(43), w-S(263), S(35));

    if (address) {
        MoveWindow(address,
            field.left+S(37), field.top+S(7),
            field.right-field.left-S(49), S(23), TRUE);

        ShowWindow(address, settings ? SW_HIDE : SW_SHOW);
    }

    if (settings) {
        int width = w-S(48);
        if (width > S(850)) width = S(850);

        int x = (w-width)/2;
        panel = R(x, S(103), width, S(400));

        int inner = width-S(32);
        int bw = (inner-S(16))/3;

        hit[A_SYSTEM] = R(x+S(16), S(198), bw, S(57));
        hit[A_LIGHT] = R(x+S(24)+bw, S(198), bw, S(57));
        hit[A_DARK] = R(x+S(32)+bw*2, S(198), bw, S(57));

        int half = (inner-S(8))/2;

        hit[A_GOOGLE] = R(x+S(16), S(307), half, S(42));
        hit[A_DDG] = R(x+S(24)+half, S(307), half, S(42));

        hit[A_FOLDER] = R(x+width-S(170), S(407), S(154), S(36));
        hit[A_RESET] = R(x+width-S(170), S(450), S(154), S(30));
        hit[A_ACCOUNTS]=R(x,S(510),width,S(46));
    }

    BOOL newPage=!settings && tabs[activeTab].blank;

    int searchWidth=w-S(80);
    if(searchWidth>S(580))searchWidth=S(580);

    int searchY=h/3+S(55);

    if(searchY<S(230))searchY=S(230);

    newField=R((w-searchWidth)/2,searchY,searchWidth,S(49));

    if(newSearch) {
        MoveWindow(newSearch,
            newField.left+S(45),
            newField.top+S(13),
            searchWidth-S(60),
            S(26),TRUE);

        ShowWindow(newSearch,newPage?SW_SHOW:SW_HIDE);
    }

    view_visible(!settings && !newPage);

    RECT content = {0, S(86), w, h};
    view_resize(content);
}

static void icon_button(HDC dc, int action, int icon) {
    RECT r = hit[action];

    if (hot == action || (settings && action == A_SETTINGS)) {
        COLORREF bg = action == A_CLOSE ? RGB(183,45,55) : c.hover;
        rounded(dc, r, bg, bg, 8);
    }

    COLORREF color = hot == A_CLOSE && action == A_CLOSE
        ? RGB(255,255,255) : c.text;

    int size = S(action >= A_MINIMIZE && action <= A_CLOSE ? 16 : 19);

    svg_draw(dc, icon,
        r.left+(r.right-r.left-size)/2,
        r.top+(r.bottom-r.top-size)/2, size, color);
}

static void option(HDC dc, int action, int icon,
    const wchar_t *label, BOOL selected) {

    RECT r = hit[action];
    COLORREF bg = selected ? c.selected :
        (hot == action ? c.hover : c.card);

    rounded(dc, r, bg, selected ? c.accent : c.border, 12);

    if (icon >= 0) {
        svg_draw(dc, icon, r.left+S(13),
            r.top+(r.bottom-r.top-S(20))/2, S(20),
            selected ? c.accent : c.muted);

        r.left += S(43);
    } else {
        r.left += S(12);
    }

    r.right -= S(15);

    text(dc, r, label, titleFont,
        selected ? c.accent : c.text, DT_LEFT);

    if (selected)
        svg_draw(dc, SVG_CHECK, r.right-S(14),
            r.top+(r.bottom-r.top-S(15))/2, S(15), c.accent);
}

static void paint_settings(HDC dc) {
    int x = panel.left, w = panel.right-panel.left;

    text(dc, R(x,S(111),w,S(35)),
        L"Settings", headingFont, c.text, DT_LEFT);

    rounded(dc, R(x,S(158),w,S(113)),
        c.card,c.border,14);

    text(dc, R(x+S(16),S(164),w-S(32),S(29)),
        L"Appearance", titleFont,c.text,DT_LEFT);

    option(dc,A_SYSTEM,SVG_SYSTEM,L"System",theme==0);
    option(dc,A_LIGHT,SVG_LIGHT,L"Light",theme==1);
    option(dc,A_DARK,SVG_DARK,L"Dark",theme==2);

    rounded(dc,R(x,S(281),w,S(83)),c.card,c.border,14);

    text(dc,R(x+S(16),S(282),w-S(32),S(23)),
        L"Search engine",titleFont,c.text,DT_LEFT);

    option(dc,A_GOOGLE,-1,L"Google",provider==0);
    option(dc,A_DDG,-1,L"DuckDuckGo",provider==1);

    rounded(dc,R(x,S(375),w,S(123)),c.card,c.border,14);

    text(dc,R(x+S(16),S(382),w-S(32),S(28)),
        L"Downloads",titleFont,c.text,DT_LEFT);

    svg_draw(dc,SVG_FOLDER,x+S(16),S(421),S(20),c.accent);

    text(dc,R(x+S(45),S(411),w-S(230),S(38)),
        folder[0] ? folder : L"Temporary session folder",
        bodyFont,c.text,DT_LEFT);

    text(dc,R(x+S(16),S(452),w-S(210),S(28)),
        folder[0] ? L"Files are retained in your chosen folder." :
                    L"Temporary downloads are removed after the session.",
        bodyFont,c.muted,DT_LEFT);

    rounded(dc,hit[A_FOLDER],
        hot==A_FOLDER?c.hover:c.selected,c.border,10);

    text(dc,hit[A_FOLDER],L"Choose folder",titleFont,c.text,DT_CENTER);

    text(dc,hit[A_RESET],L"Use temporary folder",
        bodyFont,hot==A_RESET?c.text:c.muted,DT_CENTER);

    rounded(dc,hit[A_ACCOUNTS],
        hot==A_ACCOUNTS?c.hover:c.card,c.border,12);

    svg_draw(dc,SVG_SETTINGS,x+S(15),S(523),S(20),c.accent);

    text(dc,R(x+S(45),S(510),w-S(90),S(46)),
        L"Passwords & accounts",titleFont,c.text,DT_LEFT);

    svg_draw(dc,SVG_FORWARD,x+w-S(35),S(523),S(20),c.muted);

    text(dc,R(x,S(565),w,S(25)),
        L"Blink / Evergreen",bodyFont,c.muted,DT_LEFT);
}

static void paint_tabs(HDC dc) {
    for(int i=0;i<tabCount;++i) {
        RECT r=tabRect[i];

        if(IsRectEmpty(&r))continue;

        BOOL selected=i==activeTab;
        BOOL hovered=hot==TAB_PICK+i || hot==TAB_CLOSE+i;

        if(selected||hovered)
            rounded(dc,r,selected?c.field:c.hover,
                selected?c.border:c.hover,9);

        RECT label=r;
        label.left+=S(10);
        label.right-=S(27);

        text(dc,label,
            tabs[i].title[0]?tabs[i].title:L"New tab",
            bodyFont,selected?c.text:c.muted,DT_LEFT);

        RECT close=tabCloseRect[i];

        if(hot==TAB_CLOSE+i)
            rounded(dc,close,c.hover,c.hover,6);

        svg_draw(dc,SVG_CLOSE,
            close.left+(close.right-close.left-S(13))/2,
            close.top+(close.bottom-close.top-S(13))/2,
            S(13),c.muted);
    }

    icon_button(dc,A_NEW_TAB,SVG_PLUS);
}

static void paint_new_tab(HDC dc) {
    RECT r;
    GetClientRect(window,&r);

    int middle=r.right/2;
    int y=newField.top;

    if(!svg_logo(dc,middle-S(32),y-S(132),S(64))&&appIcon)
        DrawIconEx(dc,middle-S(32),y-S(132),appIcon,
            S(64),S(64),0,NULL,DI_NORMAL);

    text(dc,R(0,y-S(62),r.right,S(48)),
        L"Search WV",headingFont,c.text,DT_CENTER);

    rounded(dc,newField,c.field,c.border,24);

    svg_draw(dc,SVG_SEARCH,newField.left+S(15),
        newField.top+S(15),S(20),c.accent);

    text(dc,R(0,newField.bottom+S(12),r.right,S(25)),
        provider?L"DuckDuckGo":L"Google",
        bodyFont,c.muted,DT_CENTER);
}

static void paint(HWND hwnd, HDC dc) {
    RECT r;
    GetClientRect(hwnd,&r);

    fill(dc,r,c.bg);
    fill(dc,R(0,0,r.right,S(36)),c.title);
    fill(dc,R(0,S(36),r.right,S(50)),c.toolbar);

    fill(dc,R(0,S(35),r.right,1),c.border);
    fill(dc,R(0,S(85),r.right,1),c.border);

    if (!svg_logo(dc,S(12),S(7),S(22)) && appIcon)
        DrawIconEx(dc,S(12),S(7),appIcon,S(22),S(22),0,NULL,DI_NORMAL);

    text(dc,R(S(43),0,S(105),S(36)),
        L"Search WV",titleFont,c.text,DT_LEFT);

    paint_tabs(dc);

    icon_button(dc,A_MINIMIZE,SVG_MINIMIZE);
    icon_button(dc,A_MAXIMIZE,IsZoomed(hwnd)?SVG_RESTORE:SVG_MAXIMIZE);
    icon_button(dc,A_CLOSE,SVG_CLOSE);

    icon_button(dc,A_BACK,SVG_BACK);
    icon_button(dc,A_FORWARD,SVG_FORWARD);
    icon_button(dc,A_RELOAD,SVG_RELOAD);
    icon_button(dc,A_HOME,SVG_HOME);
    icon_button(dc,A_DOWNLOAD,SVG_DOWNLOAD);
    icon_button(dc,A_SETTINGS,SVG_SETTINGS);

    rounded(dc,field,c.field,c.border,18);
    svg_draw(dc,SVG_SEARCH,field.left+S(11),field.top+S(8),S(18),c.muted);

    if (settings) {
        RECT label = field;
        label.left += S(37);
        text(dc,label,L"Settings",bodyFont,c.muted,DT_LEFT);
        paint_settings(dc);
    } else if(tabs[activeTab].blank) {
        paint_new_tab(dc);
    }
}

static const wchar_t *home(void) {
    return provider ? L"https://duckduckgo.com/" : L"https://www.google.com/";
}

static void open_page(const wchar_t *url) {
    tabs[activeTab].blank=FALSE;
    layout();
    view_visible(!settings);
    view_navigate(url);
    InvalidateRect(window,NULL,FALSE);
}

static void navigate(void) {
    wchar_t input[8192];
    GetWindowTextW(address,input,8192);

    wchar_t *q = input;
    while (*q == L' ' || *q == L'\t') ++q;

    if (!*q) return;

    if (!_wcsnicmp(q,L"https://",8) ||
        !_wcsnicmp(q,L"http://",7) ||
        !wcscmp(q,L"about:blank")) {

        open_page(q);
        view_focus();
        return;
    }

    if (!wcschr(q,L' ') && !wcschr(q,L'\t') &&
        wcschr(q,L'.') && !wcschr(q,L':')) {

        wchar_t url[8200];
        swprintf_s(url,8200,L"https://%ls",q);
        open_page(url);
        view_focus();
        return;
    }

    int64_t baseLength = 0;
    const uint8_t *base = qs_search_base(provider, &baseLength);

    if (!base || baseLength < 1 || baseLength > 256) return;

    int bytes = WideCharToMultiByte(CP_UTF8,0,q,-1,NULL,0,NULL,NULL);
    if (bytes <= 0) return;

    char *encoded = malloc((size_t)bytes);
    wchar_t *url = malloc(((size_t)bytes*3+(size_t)baseLength+1)*sizeof(wchar_t));

    if (!encoded || !url) {
        free(encoded); free(url);
        return;
    }

    WideCharToMultiByte(CP_UTF8,0,q,-1,encoded,bytes,NULL,NULL);

    size_t p = 0;

    for (int64_t i=0;i<baseLength;++i)
        url[p++] = base[i];

    static const wchar_t hex[] = L"0123456789ABCDEF";

    for (int i=0;i<bytes-1;++i) {
        unsigned char b = (unsigned char)encoded[i];

        if ((b>='a'&&b<='z')||(b>='A'&&b<='Z')||
            (b>='0'&&b<='9')||b=='-'||b=='_'||b=='.'||b=='~')
            url[p++] = b;
        else {
            url[p++]=L'%';
            url[p++]=hex[b>>4];
            url[p++]=hex[b&15];
        }
    }

    url[p]=0;
    open_page(url);
    view_focus();

    free(url);
    free(encoded);
}

void browser_source(const wchar_t *url) {
    if (address && url && GetFocus()!=address)
        SetWindowTextW(address,url);
}

static void toggle_settings(BOOL on) {
    settings = on;
    hot = A_NONE;
    layout();
    view_visible(!on&&!tabs[activeTab].blank);

    if (!on) view_focus();
    else SetFocus(window);

    InvalidateRect(window,NULL,FALSE);
}

static void tab_select(int index) {
    if(index<0||index>=tabCount)return;

    activeTab=index;

    if(settings)toggle_settings(FALSE);

    SetFocus(window);
    SetWindowTextW(address,L"");

    view_select_tab(tabs[index].id);
    layout();
    InvalidateRect(window,NULL,FALSE);
}

static int tab_add_model(void) {
    if(tabCount>=MAX_TABS)return 0;

    int index=tabCount++;
    tabs[index].id=nextTabId++;
    tabs[index].blank=TRUE;
    wcscpy_s(tabs[index].title,128,L"New tab");

    tab_select(index);

    return tabs[index].id;
}

static void tab_remove(int index) {
    if(index<0||index>=tabCount)return;

    if(tabCount==1) {
        SendMessageW(window,WM_CLOSE,0,0);
        return;
    }

    int removed=tabs[index].id;

    for(int i=index;i<tabCount-1;++i)
        tabs[i]=tabs[i+1];

    tabCount--;

    if(index<activeTab)activeTab--;
    if(activeTab>=tabCount)activeTab=tabCount-1;

    tab_select(activeTab);
    view_close_tab(removed);
}

void browser_tab_source(int id,const wchar_t *url) {
    if(!url)return;

    for(int i=0;i<tabCount;++i) {
        if(tabs[i].id!=id)continue;

        BOOL blank=!wcscmp(url,L"about:blank")||!url[0];
        BOOL changed=tabs[i].blank!=blank;

        tabs[i].blank=blank;

        if(i==activeTab) {
            browser_source(blank?L"":url);

            if(changed) {
                layout();
                InvalidateRect(window,NULL,FALSE);
            }
        }

        break;
    }
}

void browser_tab_title(int id,const wchar_t *title) {
    if(!title)return;

    for(int i=0;i<tabCount;++i) {
        if(tabs[i].id==id) {
            wcsncpy_s(tabs[i].title,128,
                title[0]?title:L"New tab",_TRUNCATE);

            InvalidateRect(window,&tabRect[i],FALSE);
            break;
        }
    }
}

int browser_popup(void) {
    return tab_add_model();
}

static void preferences_changed(void) {
    save_preferences();
    apply_theme();
    cue();
    view_preferences(theme,folder);
    InvalidateRect(window,NULL,FALSE);
}

static void action(int a) {
    if(a>=TAB_CLOSE && a<TAB_CLOSE+MAX_TABS) {
        tab_remove(a-TAB_CLOSE);
        return;
    }

    if(a>=TAB_PICK && a<TAB_PICK+MAX_TABS) {
        tab_select(a-TAB_PICK);
        return;
    }
    switch (a) {
    case A_NEW_TAB: {
        int id=tab_add_model();

        if(id) {
            view_new_tab(id,L"about:blank");
            SetFocus(newSearch?newSearch:address);
        }

        break;
    }

    case A_CLOSE_TAB:
        tab_remove(activeTab);
        break;

    case A_NEXT_TAB:
        tab_select((activeTab+1)%tabCount);
        break;

    case A_PREV_TAB:
        tab_select((activeTab+tabCount-1)%tabCount);
        break;

    case A_ACCOUNTS:
        accounts_open(window,is_dark());
        break;

    case A_BACK:
        if(settings) toggle_settings(FALSE);
        view_back();
        break;
    case A_FORWARD:
        if(settings) toggle_settings(FALSE);
        view_forward();
        break;
    case A_RELOAD:
        if(settings) toggle_settings(FALSE);
        view_reload();
        break;
    case A_HOME:
        if(settings) toggle_settings(FALSE);
        open_page(home());
        break;
    case A_DOWNLOAD:
        /* SWVD_TOOLBAR_V1 */
        swvd_show(GetActiveWindow());
        break; view_downloads(); break;
    case A_SETTINGS: toggle_settings(!settings); break;
    case A_MINIMIZE: ShowWindow(window,SW_MINIMIZE); break;
    case A_MAXIMIZE:
        ShowWindow(window,IsZoomed(window)?SW_RESTORE:SW_MAXIMIZE);
        break;
    case A_CLOSE: SendMessageW(window,WM_CLOSE,0,0); break;

    case A_SYSTEM:
    case A_LIGHT:
    case A_DARK:
        theme=a-A_SYSTEM;
        preferences_changed();
        break;

    case A_GOOGLE:
    case A_DDG:
        provider=a-A_GOOGLE;
        preferences_changed();
        break;

    case A_FOLDER: {
        wchar_t selected[4096]={0};

        if (view_choose_folder(window,selected,4096)) {
            wcscpy_s(folder,4096,selected);
            preferences_changed();
        }
        break;
    }

    case A_RESET:
        folder[0]=0;
        preferences_changed();
        break;

    case A_FOCUS:
        if(settings) toggle_settings(FALSE);
        SetFocus(address);
        SendMessageW(address,EM_SETSEL,0,-1);
        break;
    }
}

static void invalidate_hit(HWND hwnd,int value) {
    if(value>=TAB_CLOSE && value<TAB_CLOSE+MAX_TABS)
        InvalidateRect(hwnd,&tabRect[value-TAB_CLOSE],FALSE);
    else if(value>=TAB_PICK && value<TAB_PICK+MAX_TABS)
        InvalidateRect(hwnd,&tabRect[value-TAB_PICK],FALSE);
    else if(value>0 && value<A_COUNT)
        InvalidateRect(hwnd,&hit[value],FALSE);
}

static int hit_test(POINT p) {
    for(int i=0;i<tabCount;++i) {
        if(PtInRect(&tabCloseRect[i],p))return TAB_CLOSE+i;
        if(PtInRect(&tabRect[i],p))return TAB_PICK+i;
    }
    for(int i=1;i<A_COUNT;++i)
        if(PtInRect(&hit[i],p)) return i;

    return A_NONE;
}

static LRESULT CALLBACK address_proc(
    HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data
) {
    (void)id; (void)data;

    if(msg==WM_KEYDOWN && wp==VK_RETURN) {
        if(hwnd==newSearch) {
            wchar_t query[8192]={0};
            GetWindowTextW(newSearch,query,8192);
            SetWindowTextW(address,query);
            SetWindowTextW(newSearch,L"");
        }

        navigate();
        return 0;
    }

    if(msg==WM_CHAR && wp==VK_RETURN) return 0;

    return DefSubclassProc(hwnd,msg,wp,lp);
}

static LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    switch(msg) {
    case WM_NCCALCSIZE:
        return 0;
    case WM_NCPAINT:
        return 0;
    case WM_NCACTIVATE:
        return TRUE;

    case WM_GETMINMAXINFO: {
        MINMAXINFO *m=(MINMAXINFO*)lp;
        MONITORINFO info={sizeof(info)};

        if(GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&info)) {
            m->ptMaxPosition.x=info.rcWork.left-info.rcMonitor.left;
            m->ptMaxPosition.y=info.rcWork.top-info.rcMonitor.top;
            m->ptMaxSize.x=info.rcWork.right-info.rcWork.left;
            m->ptMaxSize.y=info.rcWork.bottom-info.rcWork.top;
        }

        m->ptMinTrackSize.x=S(720);
        m->ptMinTrackSize.y=S(620);
        return 0;
    }

    case WM_NCHITTEST: {
        POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd,&p);
        RECT r;
        GetClientRect(hwnd,&r);

        if(!IsZoomed(hwnd)) {
            int b=S(5);
            BOOL l=p.x<b, rt=p.x>=r.right-b;
            BOOL t=p.y<b, bt=p.y>=r.bottom-b;

            if(t&&l)return HTTOPLEFT;
            if(t&&rt)return HTTOPRIGHT;
            if(bt&&l)return HTBOTTOMLEFT;
            if(bt&&rt)return HTBOTTOMRIGHT;
            if(l)return HTLEFT;
            if(rt)return HTRIGHT;
            if(t)return HTTOP;
            if(bt)return HTBOTTOM;
        }

        if(p.y<S(36)&&p.x<r.right-S(138)&&hit_test(p)==A_NONE)
            return HTCAPTION;

        return HTCLIENT;
    }

    case WM_CREATE:
        window=hwnd;
        dpi=GetDpiForWindow(hwnd);
        if(!dpi)dpi=96;

        tabs[0].id=1;
        tabs[0].blank=TRUE;
        wcscpy_s(tabs[0].title,128,L"New tab");

        load_preferences();
        apply_theme();
        fonts();

        appIcon=LoadIconW(GetModuleHandleW(NULL),
            MAKEINTRESOURCEW(IDI_SEARCHWV));

        SendMessageW(hwnd,WM_SETICON,ICON_BIG,(LPARAM)appIcon);
        SendMessageW(hwnd,WM_SETICON,ICON_SMALL,(LPARAM)appIcon);

        address=CreateWindowExW(0,L"EDIT",L"",
            WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,
            0,0,0,0,hwnd,NULL,GetModuleHandleW(NULL),NULL);

        if(!address)return -1;

        SendMessageW(address,WM_SETFONT,(WPARAM)bodyFont,TRUE);
        SendMessageW(address,EM_SETLIMITTEXT,8191,0);
        SetWindowSubclass(address,address_proc,1,0);

        newSearch=CreateWindowExW(0,L"EDIT",L"",
            WS_CHILD|WS_TABSTOP|ES_AUTOHSCROLL,
            0,0,0,0,hwnd,NULL,GetModuleHandleW(NULL),NULL);

        if(newSearch) {
            SendMessageW(newSearch,WM_SETFONT,(WPARAM)bodyFont,TRUE);
            SendMessageW(newSearch,EM_SETLIMITTEXT,8191,0);
            SetWindowSubclass(newSearch,address_proc,2,0);
        }
        cue();
        layout();
        return 0;

    case WM_SIZE:
        layout();
        InvalidateRect(hwnd,NULL,FALSE);
        return 0;

    case WM_DPICHANGED: {
        dpi=HIWORD(wp);
        fonts();

        RECT *r=(RECT*)lp;
        SetWindowPos(hwnd,NULL,r->left,r->top,
            r->right-r->left,r->bottom-r->top,
            SWP_NOZORDER|SWP_NOACTIVATE);

        layout();
        return 0;
    }

    case WM_SETTINGCHANGE:
        if(theme==0) apply_theme();
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp,c.text);
        SetBkColor((HDC)wp,c.field);
        return (LRESULT)fieldBrush;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc=BeginPaint(hwnd,&ps);
        paint(hwnd,dc);
        EndPaint(hwnd,&ps);
        return 0;
    }

    case WM_MOUSEMOVE: {
        POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        int next=hit_test(p);

        if(next!=hot) {
            int old=hot;
            hot=next;
            if(old)invalidate_hit(hwnd,old);
            if(next)invalidate_hit(hwnd,next);
        }

        TRACKMOUSEEVENT track={sizeof(track),TME_LEAVE,hwnd,0};
        TrackMouseEvent(&track);
        return 0;
    }

    case WM_MOUSELEAVE:
        if(hot)invalidate_hit(hwnd,hot);
        hot=A_NONE;
        return 0;

    case WM_LBUTTONDOWN: {
        POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        pressed=hit_test(p);

        if(!pressed && !settings &&
            tabs[activeTab].blank &&
            PtInRect(&newField,p) && newSearch)
            SetFocus(newSearch);

        if(pressed)SetCapture(hwnd);
        return 0;
    }

    case WM_LBUTTONUP: {
        POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        int a=hit_test(p), previous=pressed;
        pressed=A_NONE;

        if(GetCapture()==hwnd)ReleaseCapture();
        if(a && a==previous)action(a);

        return 0;
    }

    case SWV_ACTION:
        action((int)wp);
        return 0;

    case SWV_ERROR:
        MessageBoxW(hwnd,L"WebView2 failed to initialize. Check the Evergreen Runtime.",
            L"Search WV",MB_OK|MB_ICONERROR);
        return 0;

    case SWV_TAB_CLOSED:
        for(int i=0;i<tabCount;++i)
            if(tabs[i].id==(int)wp) {
                tab_remove(i);
                break;
            }
        return 0;

    case WM_TIMER:
        if(wp==SWV_CLOSE_TIMER)view_finish_close();
        return 0;

    case WM_CLOSE:
        accounts_close();
        view_close();
        return 0;

    case SWV_CLOSED:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd,msg,wp,lp);
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE previous,PWSTR cmd,int show) {
    (void)previous;
    (void)cmd;

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    if(FAILED(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED)))
        return 1;

    goose_init(0,NULL);
    svg_init();

    WNDCLASSW wc={0};
    wc.lpfnWndProc=proc;
    wc.hInstance=instance;
    wc.hCursor=LoadCursorW(NULL,IDC_ARROW);
    wc.lpszClassName=L"SearchWV.Native";
    wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(IDI_SEARCHWV));
    wc.style=CS_DBLCLKS;

    if(!RegisterClassW(&wc))return 1;

    HWND hwnd=CreateWindowExW(0,wc.lpszClassName,L"Search WV",
        WS_POPUP|WS_THICKFRAME|WS_SYSMENU|WS_MINIMIZEBOX|
        WS_MAXIMIZEBOX|WS_CLIPCHILDREN,
        CW_USEDEFAULT,CW_USEDEFAULT,1200,800,
        NULL,NULL,instance,NULL);

    if(!hwnd)return 2;

    SetWindowPos(hwnd,NULL,0,0,0,0,
        SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);

    ShowWindow(hwnd,show);
    UpdateWindow(hwnd);

    view_preferences(theme,folder);

    if(!view_create(hwnd,L"about:blank"))
        PostMessageW(hwnd,SWV_ERROR,0,0);

    MSG msg={0};

    while(GetMessageW(&msg,NULL,0,0)>0) {
        if(accounts_message(&msg))continue;
        if(msg.message==WM_KEYDOWN || msg.message==WM_SYSKEYDOWN) {
            int ctrl=GetKeyState(VK_CONTROL)&0x8000;
            int alt=GetKeyState(VK_MENU)&0x8000;

            if(ctrl && msg.wParam=='T') {
                action(A_NEW_TAB);
                continue;
            }

            if(ctrl && msg.wParam=='W') {
                action(A_CLOSE_TAB);
                continue;
            }

            if(ctrl && msg.wParam==VK_TAB) {
                action((GetKeyState(VK_SHIFT)&0x8000)?
                    A_PREV_TAB:A_NEXT_TAB);
                continue;
            }

            if(ctrl && msg.wParam=='L') {
                action(A_FOCUS);
                continue;
            }

            if(ctrl && msg.wParam==VK_OEM_COMMA) {
                action(A_SETTINGS);
                continue;
            }

            if(msg.wParam==VK_F5) {
                action(A_RELOAD);
                continue;
            }

            if(alt && (msg.wParam==VK_LEFT||msg.wParam==VK_RIGHT)) {
                action(msg.wParam==VK_LEFT?A_BACK:A_FORWARD);
                continue;
            }
        }

        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if(bodyFont)DeleteObject(bodyFont);
    if(titleFont)DeleteObject(titleFont);
    if(headingFont)DeleteObject(headingFont);
    if(fieldBrush)DeleteObject(fieldBrush);

    svg_shutdown();
    goose_exit();
    CoUninitialize();

    return (int)msg.wParam;
}

BOOL swv_dark_mode(void){return is_dark();}
'@
$before['src/webview2_adapter.cpp']='D8990EF1695EA72195FBA04E5E268FD21DF1E0D2A9F08F3D6C8524A996BAC4F5'
$payload['src/webview2_adapter.cpp']=@'
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl.h>
#include <WebView2.h>
#include "login_suggestions.h"
#include <string>
#include <map>
#include <memory>
#include <set>
#include "ui.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

struct Tab {
    int id=0;
    bool starting=false;
    bool closed=false;
    bool showing=false;

    std::wstring pending=L"about:blank";

    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> web;

    ComPtr<ICoreWebView2NewWindowRequestedEventArgs> popup;
    ComPtr<ICoreWebView2Deferral> deferral;
};

static HWND parent;
static ComPtr<ICoreWebView2Environment> env;
static std::map<int,std::shared_ptr<Tab>> tabs;

static int active=1;
static int theme=0;

static BOOL visible=TRUE;
static bool closing=false;
static bool finished=false;

static RECT bounds={0,86,1000,700};

static std::wstring session;
static std::wstring profileFolder;
static std::wstring downloadFolder;

static HANDLE sessionLock=INVALID_HANDLE_VALUE;

static std::shared_ptr<Tab> find_tab(int id) {
    auto i=tabs.find(id);
    return i==tabs.end()?nullptr:i->second;
}

static std::shared_ptr<Tab> current() {
    return find_tab(active);
}

static void remove_session(const std::wstring &path) {
    if(path.empty())return;

    std::wstring source=path;
    source.push_back(L'\0');

    SHFILEOPSTRUCTW op={};
    op.wFunc=FO_DELETE;
    op.pFrom=source.c_str();
    op.fFlags=FOF_NOCONFIRMATION|FOF_NOERRORUI|FOF_SILENT;

    SHFileOperationW(&op);
}

static std::wstring make_session() {
    wchar_t temp[MAX_PATH]={0};

    if(!GetTempPathW(MAX_PATH,temp))return {};

    std::wstring root=std::wstring(temp)+L"Search WV";
    CreateDirectoryW(root.c_str(),nullptr);

    WIN32_FIND_DATAW data={};

    HANDLE find=FindFirstFileW(
        (root+L"\\Session-*").c_str(),&data);

    if(find!=INVALID_HANDLE_VALUE) {
        do {
            if(!(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) ||
                (data.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT))
                continue;

            std::wstring path=root+L"\\"+data.cFileName;

            HANDLE lock=CreateFileW(
                (path+L"\\owner.lock").c_str(),
                GENERIC_READ,0,nullptr,OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL,nullptr);

            if(lock!=INVALID_HANDLE_VALUE) {
                CloseHandle(lock);
                remove_session(path);
            }

        }while(FindNextFileW(find,&data));

        FindClose(find);
    }

    GUID id={};
    wchar_t name[64]={0};

    if(FAILED(CoCreateGuid(&id)))return {};
    if(!StringFromGUID2(id,name,64))return {};

    std::wstring path=root+L"\\Session-"+name;

    if(!CreateDirectoryW(path.c_str(),nullptr))return {};

    sessionLock=CreateFileW(
        (path+L"\\owner.lock").c_str(),
        GENERIC_READ|GENERIC_WRITE,0,nullptr,CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL,nullptr);

    if(sessionLock==INVALID_HANDLE_VALUE) {
        remove_session(path);
        return {};
    }

    CreateDirectoryW((path+L"\\Downloads").c_str(),nullptr);

    return path;
}

static std::wstring make_profile() {
    PWSTR local=nullptr;

    if(FAILED(SHGetKnownFolderPath(
        FOLDERID_LocalAppData,0,nullptr,&local)))
        return {};

    std::wstring path=std::wstring(local)+L"\\Search WV\\Profile";
    CoTaskMemFree(local);

    SHCreateDirectoryExW(nullptr,path.c_str(),nullptr);

    DWORD attributes=GetFileAttributesW(path.c_str());

    if(attributes==INVALID_FILE_ATTRIBUTES ||
        !(attributes&FILE_ATTRIBUTE_DIRECTORY))
        return {};

    return path;
}

static std::wstring downloads() {
    if(!downloadFolder.empty())return downloadFolder;
    if(session.empty())return {};

    return session+L"\\Downloads";
}

static ComPtr<ICoreWebView2Profile> get_profile(
    const std::shared_ptr<Tab> &tab
) {
    ComPtr<ICoreWebView2Profile> result;

    if(!tab||!tab->web)return result;

    ComPtr<ICoreWebView2_13> v13;

    if(SUCCEEDED(tab->web.As(&v13)))
        v13->get_Profile(&result);

    return result;
}

static void apply_profile(const std::shared_ptr<Tab> &tab) {
    auto profile=get_profile(tab);

    if(!profile)return;

    COREWEBVIEW2_PREFERRED_COLOR_SCHEME scheme=
        theme==1?COREWEBVIEW2_PREFERRED_COLOR_SCHEME_LIGHT:
        theme==2?COREWEBVIEW2_PREFERRED_COLOR_SCHEME_DARK:
                 COREWEBVIEW2_PREFERRED_COLOR_SCHEME_AUTO;

    profile->put_PreferredColorScheme(scheme);

    std::wstring path=downloads();

    if(!path.empty())
        profile->put_DefaultDownloadFolderPath(path.c_str());

    // Search WV handles new password saves.
    ComPtr<ICoreWebView2Profile6> profile6;

    if(SUCCEEDED(profile.As(&profile6))) {
        profile6->put_IsPasswordAutosaveEnabled(FALSE);

        // Do not collect unrelated general form autofill data.
        profile6->put_IsGeneralAutofillEnabled(FALSE);
    }
}

static void update_source(const std::shared_ptr<Tab> &tab) {
    if(!tab||!tab->web)return;

    LPWSTR source=nullptr;

    if(SUCCEEDED(tab->web->get_Source(&source))&&source) {
        browser_tab_source(tab->id,source);
        CoTaskMemFree(source);
    }
}

static void update_title(const std::shared_ptr<Tab> &tab) {
    if(!tab||!tab->web)return;

    LPWSTR title=nullptr;

    if(SUCCEEDED(tab->web->get_DocumentTitle(&title))&&title) {
        browser_tab_title(tab->id,title);
        CoTaskMemFree(title);
    }
}

static void suspend_tab(const std::shared_ptr<Tab> &tab) {
    if(!tab||!tab->web)return;

    ComPtr<ICoreWebView2_3> v3;

    if(FAILED(tab->web.As(&v3)))return;

    int id=tab->id;

    v3->TrySuspend(
        Callback<ICoreWebView2TrySuspendCompletedHandler>(
            [id](HRESULT,BOOL)->HRESULT {
                // Handle rapid switching while suspension was pending.
                auto t=find_tab(id);

                if(t && t->showing && t->web) {
                    ComPtr<ICoreWebView2_3> resumed;

                    if(SUCCEEDED(t->web.As(&resumed)))
                        resumed->Resume();
                }

                return S_OK;
            }).Get());
}

static void refresh_visibility() {
    for(auto &entry:tabs) {
        auto t=entry.second;

        if(!t->controller)continue;

        bool show=!closing && visible &&
            t->id==active;

        if(show) {
            t->controller->put_Bounds(bounds);
            t->controller->put_IsVisible(TRUE);

            if(!t->showing && t->web) {
                ComPtr<ICoreWebView2_3> v3;

                if(SUCCEEDED(t->web.As(&v3)))
                    v3->Resume();
            }

            t->showing=true;
        } else if(t->showing) {
            t->controller->put_IsVisible(FALSE);
            t->showing=false;

            suspend_tab(t);
        }
    }
}

static void register_downloads(const std::shared_ptr<Tab> &tab) {
    ComPtr<ICoreWebView2_4> v4;

    if(FAILED(tab->web.As(&v4)))return;

    EventRegistrationToken token={};

    v4->add_DownloadStarting(
        Callback<ICoreWebView2DownloadStartingEventHandler>(
            [](ICoreWebView2*,ICoreWebView2DownloadStartingEventArgs *args)
                ->HRESULT {

                LPWSTR original=nullptr;

                if(FAILED(args->get_ResultFilePath(&original))||!original) {
                    args->put_Cancel(TRUE);
                    return S_OK;
                }

                std::wstring name=original;
                CoTaskMemFree(original);

                size_t slash=name.find_last_of(L"\\/");

                if(slash!=std::wstring::npos)
                    name=name.substr(slash+1);

                std::wstring dir=downloads();

                if(dir.empty()||name.empty()||name==L"."||name==L"..") {
                    args->put_Cancel(TRUE);
                    return S_OK;
                }

                SHCreateDirectoryExW(nullptr,dir.c_str(),nullptr);

                std::wstring target=dir+L"\\"+name;

                size_t dot=name.find_last_of(L'.');

                std::wstring stem=dot==std::wstring::npos
                    ?name:name.substr(0,dot);

                std::wstring ext=dot==std::wstring::npos
                    ?L"":name.substr(dot);

                for(int i=1;
                    GetFileAttributesW(target.c_str())!=INVALID_FILE_ATTRIBUTES;
                    ++i) {

                    target=dir+L"\\"+stem+
                        L" ("+std::to_wstring(i)+L")"+ext;
                }

                if(FAILED(args->put_ResultFilePath(target.c_str()))) {
                    args->put_Cancel(TRUE);
                    return S_OK;
                }

                args->put_Handled(TRUE);

                return S_OK;
            }).Get(),&token);
}

static void start_tab(const std::shared_ptr<Tab> &tab);

static void complete_popup(
    const std::shared_ptr<Tab> &tab,bool success
) {
    if(tab->popup) {
        if(success && tab->web) {
            if(FAILED(tab->popup->put_NewWindow(tab->web.Get())))
                tab->popup->put_Handled(TRUE);
        } else {
            tab->popup->put_Handled(TRUE);
        }

        if(tab->deferral)tab->deferral->Complete();

        tab->popup.Reset();
        tab->deferral.Reset();
    }
}

static void setup_events(const std::shared_ptr<Tab> &tab) {
    int id=tab->id;
    EventRegistrationToken token={};

    tab->web->add_SourceChanged(
        Callback<ICoreWebView2SourceChangedEventHandler>(
            [id](ICoreWebView2*,ICoreWebView2SourceChangedEventArgs*)
                ->HRESULT {

                update_source(find_tab(id));
                return S_OK;
            }).Get(),&token);

    tab->web->add_DocumentTitleChanged(
        Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
            [id](ICoreWebView2*,IUnknown*)->HRESULT {
                update_title(find_tab(id));
                return S_OK;
            }).Get(),&token);

    tab->web->add_WindowCloseRequested(
        Callback<ICoreWebView2WindowCloseRequestedEventHandler>(
            [id](ICoreWebView2*,IUnknown*)->HRESULT {
                PostMessageW(parent,SWV_TAB_CLOSED,id,0);
                return S_OK;
            }).Get(),&token);

    tab->web->add_NewWindowRequested(
        Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [](ICoreWebView2*,ICoreWebView2NewWindowRequestedEventArgs *args)
                ->HRESULT {

                if(closing) {
                    args->put_Handled(TRUE);
                    return S_OK;
                }

                ComPtr<ICoreWebView2Deferral> deferral;

                if(FAILED(args->GetDeferral(&deferral))) {
                    args->put_Handled(TRUE);
                    return S_OK;
                }

                int newId=browser_popup();

                if(!newId) {
                    args->put_Handled(TRUE);
                    deferral->Complete();
                    return S_OK;
                }

                auto t=std::make_shared<Tab>();

                t->id=newId;
                t->popup=args;
                t->deferral=deferral;

                tabs[newId]=t;
                active=newId;

                start_tab(t);
                refresh_visibility();

                return S_OK;
            }).Get(),&token);

    tab->controller->add_AcceleratorKeyPressed(
        Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
            [](ICoreWebView2Controller*,
               ICoreWebView2AcceleratorKeyPressedEventArgs *args)
                ->HRESULT {

                COREWEBVIEW2_KEY_EVENT_KIND kind;
                UINT key=0;

                args->get_KeyEventKind(&kind);
                args->get_VirtualKey(&key);

                if(kind!=COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN &&
                   kind!=COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN)
                    return S_OK;

                bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)!=0;
                bool alt=(GetKeyState(VK_MENU)&0x8000)!=0;
                bool shift=(GetKeyState(VK_SHIFT)&0x8000)!=0;

                int action=A_NONE;

                if(ctrl&&key=='T')action=A_NEW_TAB;
                else if(ctrl&&key=='W')action=A_CLOSE_TAB;
                else if(ctrl&&key==VK_TAB)
                    action=shift?A_PREV_TAB:A_NEXT_TAB;

                else if(ctrl&&key=='L')action=A_FOCUS;
                else if(ctrl&&key==VK_OEM_COMMA)action=A_SETTINGS;
                else if(key==VK_F5)action=A_RELOAD;
                else if(alt&&key==VK_LEFT)action=A_BACK;
                else if(alt&&key==VK_RIGHT)action=A_FORWARD;

                if(action!=A_NONE) {
                    args->put_Handled(TRUE);
                    PostMessageW(parent,SWV_ACTION,action,0);
                }

                return S_OK;
            }).Get(),&token);

    register_downloads(tab);
}

static void start_tab(const std::shared_ptr<Tab> &tab) {
    if(!env||!tab||tab->starting||tab->closed||closing)
        return;

    tab->starting=true;

    HRESULT result=env->CreateCoreWebView2Controller(
        parent,

        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [tab](HRESULT hr,ICoreWebView2Controller *created)->HRESULT {

                if(tab->closed||closing) {
                    if(created)created->Close();

                    complete_popup(tab,false);
                    return S_OK;
                }

                if(FAILED(hr)||!created) {
                    complete_popup(tab,false);
                    browser_tab_title(tab->id,L"Unable to load tab");
                    return S_OK;
                }

                tab->controller=created;

                if(FAILED(swv_login::get_web(created, &tab->web))) {
                    complete_popup(tab,false);

                    created->Close();
                    tab->controller.Reset();

                    browser_tab_title(tab->id,L"Unable to load tab");
                    return S_OK;
                }

                created->put_Bounds(bounds);
                created->put_IsVisible(FALSE);
                tab->showing=false;

                setup_events(tab);
                apply_profile(tab);

                // Authentication popups retain their opener relationship.
                if(tab->popup)
                    complete_popup(tab,true);
                else
                    tab->web->Navigate(tab->pending.c_str());

                refresh_visibility();

                return S_OK;
            }).Get());

    if(FAILED(result)) {
        complete_popup(tab,false);

        browser_tab_title(tab->id,L"Unable to create tab");
    }
}

extern "C" BOOL view_create(HWND hwnd,const wchar_t *home) {
    parent=hwnd;
    closing=false;
    finished=false;

    session=make_session();
    profileFolder=make_profile();

    if(session.empty()||profileFolder.empty())return FALSE;

    auto first=std::make_shared<Tab>();

    first->id=1;
    first->pending=home?home:L"about:blank";

    tabs[1]=first;
    active=1;

    // Permanent user data folder. Never delete it during session cleanup.
    HRESULT result=CreateCoreWebView2EnvironmentWithOptions(
        nullptr,profileFolder.c_str(),nullptr,

        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [](HRESULT hr,ICoreWebView2Environment *created)->HRESULT {

                if(closing)return S_OK;

                if(FAILED(hr)||!created) {
                    PostMessageW(parent,SWV_ERROR,0,0);
                    return S_OK;
                }

                env=created;

                for(auto &entry:tabs)
                    start_tab(entry.second);

                return S_OK;
            }).Get());

    return SUCCEEDED(result);
}

extern "C" void view_new_tab(int id,const wchar_t *url) {
    if(closing)return;

    auto t=std::make_shared<Tab>();

    t->id=id;
    t->pending=url?url:L"about:blank";

    tabs[id]=t;
    active=id;

    start_tab(t);
    refresh_visibility();
}

extern "C" void view_select_tab(int id) {
    active=id;

    refresh_visibility();
    update_source(current());
}

static void release_tab(const std::shared_ptr<Tab> &tab) {
    if(!tab)return;

    tab->closed=true;
    complete_popup(tab,false);

    if(tab->controller)tab->controller->Close();

    tab->web.Reset();
    tab->controller.Reset();
}

extern "C" void view_close_tab(int id) {
    auto i=tabs.find(id);

    if(i==tabs.end())return;

    release_tab(i->second);
    tabs.erase(i);
}

extern "C" void view_resize(RECT r) {
    bounds=r;

    auto t=current();

    if(t&&t->controller&&r.right>r.left&&r.bottom>r.top)
        t->controller->put_Bounds(r);
}

extern "C" void view_visible(BOOL value) {
    visible=value;
    refresh_visibility();
}

extern "C" void view_navigate(const wchar_t *url) {
    auto t=current();

    if(!t||!url)return;

    t->pending=url;

    if(t->web)t->web->Navigate(url);
}

extern "C" void view_back(void) {
    auto t=current();

    if(!t||!t->web)return;

    BOOL enabled=FALSE;

    t->web->get_CanGoBack(&enabled);

    if(enabled)t->web->GoBack();
}

extern "C" void view_forward(void) {
    auto t=current();

    if(!t||!t->web)return;

    BOOL enabled=FALSE;

    t->web->get_CanGoForward(&enabled);

    if(enabled)t->web->GoForward();
}

extern "C" void view_reload(void) {
    auto t=current();

    if(t&&t->web)t->web->Reload();
}

extern "C" void view_focus(void) {
    auto t=current();

    if(t&&t->controller&&visible)
        t->controller->MoveFocus(
            COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

extern "C" void view_preferences(int value,const wchar_t *folder) {
    theme=value;
    downloadFolder=folder?folder:L"";

    for(auto &entry:tabs)
        apply_profile(entry.second);
}

extern "C" void view_downloads(void) {
    std::wstring dir=downloads();

    if(!dir.empty()) {
        SHCreateDirectoryExW(nullptr,dir.c_str(),nullptr);

        ShellExecuteW(parent,L"open",dir.c_str(),
            nullptr,nullptr,SW_SHOWNORMAL);
    }
}

extern "C" BOOL view_choose_folder(
    HWND owner,wchar_t *result,DWORD length
) {
    ComPtr<IFileDialog> dialog;

    if(FAILED(CoCreateInstance(
        CLSID_FileOpenDialog,nullptr,
        CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog))))
        return FALSE;

    DWORD options=0;
    dialog->GetOptions(&options);

    dialog->SetOptions(options|
        FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST);

    dialog->SetTitle(L"Choose download folder");

    if(FAILED(dialog->Show(owner)))return FALSE;

    ComPtr<IShellItem> item;

    if(FAILED(dialog->GetResult(&item)))return FALSE;

    PWSTR name=nullptr;

    if(FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&name)))
        return FALSE;

    BOOL ok=wcslen(name)<length;

    if(ok)wcscpy_s(result,length,name);

    CoTaskMemFree(name);

    return ok;
}

extern "C" void view_finish_close(void) {
    if(finished)return;

    finished=true;

    KillTimer(parent,SWV_CLOSE_TIMER);

    for(auto &entry:tabs)
        release_tab(entry.second);

    tabs.clear();
    env.Reset();

    if(sessionLock!=INVALID_HANDLE_VALUE) {
        CloseHandle(sessionLock);
        sessionLock=INVALID_HANDLE_VALUE;
    }

    // Only temporary session files are removed here.
    remove_session(session);
    session.clear();

    PostMessageW(parent,SWV_CLOSED,0,0);
}

extern "C" void view_close(void) {
    if(closing)return;

    closing=true;

    ComPtr<ICoreWebView2Profile> profile;

    for(auto &entry:tabs) {
        auto t=entry.second;

        if(!profile)profile=get_profile(t);

        if(t->controller)t->controller->put_IsVisible(FALSE);
    }

    ComPtr<ICoreWebView2Profile2> profile2;

    if(profile && SUCCEEDED(profile.As(&profile2))) {

        // Clear disposable browsing data without removing passwords,
        // account cookies, or the site storage required for sign-ins.
        auto kinds=static_cast<COREWEBVIEW2_BROWSING_DATA_KINDS>(
            COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE |
            COREWEBVIEW2_BROWSING_DATA_KINDS_DOWNLOAD_HISTORY |
            COREWEBVIEW2_BROWSING_DATA_KINDS_BROWSING_HISTORY
        );

        SetTimer(parent,SWV_CLOSE_TIMER,5000,nullptr);

        HRESULT hr=profile2->ClearBrowsingData(
            kinds,

            Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>(
                [](HRESULT)->HRESULT {
                    view_finish_close();
                    return S_OK;
                }).Get());

        if(SUCCEEDED(hr))return;
    }

    view_finish_close();
}
static std::shared_ptr<Tab> ready_tab() {
    auto t=current();

    if(t&&t->web)return t;

    for(auto &entry:tabs)
        if(entry.second->web)return entry.second;

    return nullptr;
}

static ComPtr<ICoreWebView2CookieManager> cookie_manager() {
    ComPtr<ICoreWebView2CookieManager> result;

    auto tab=ready_tab();

    if(!tab)return result;

    ComPtr<ICoreWebView2_2> v2;

    if(SUCCEEDED(tab->web.As(&v2)))
        v2->get_CookieManager(&result);

    return result;
}

static void status_text(HWND status,const wchar_t *text) {
    if(status&&IsWindow(status))
        SetWindowTextW(status,text);
}

extern "C" void view_list_sites(HWND list,HWND status) {
    auto cookies=cookie_manager();

    if(!cookies) {
        status_text(status,L"Browser is still starting. Click Refresh.");
        return;
    }

    status_text(status,L"Reading saved website domains...");

    HRESULT result=cookies->GetCookies(
        L"",

        Callback<ICoreWebView2GetCookiesCompletedHandler>(
            [list,status](HRESULT hr,ICoreWebView2CookieList *items)->HRESULT {

                if(!IsWindow(list))return S_OK;

                if(FAILED(hr)||!items) {
                    status_text(status,L"Unable to list website data.");
                    return S_OK;
                }

                std::set<std::wstring> domains;
                UINT count=0;

                items->get_Count(&count);

                for(UINT i=0;i<count;++i) {
                    ComPtr<ICoreWebView2Cookie> cookie;

                    if(FAILED(items->GetValueAtIndex(i,&cookie)))
                        continue;

                    LPWSTR domain=nullptr;

                    if(SUCCEEDED(cookie->get_Domain(&domain))&&domain) {
                        domains.insert(domain);
                        CoTaskMemFree(domain);
                    }
                }

                SendMessageW(list,LB_RESETCONTENT,0,0);

                for(const auto &domain:domains)
                    SendMessageW(list,LB_ADDSTRING,0,
                        (LPARAM)domain.c_str());

                status_text(status,domains.empty()
                    ? L"No saved website cookies."
                    : L"Website domains refreshed.");

                return S_OK;
            }).Get());

    if(FAILED(result))
        status_text(status,L"Unable to load website domains.");
}

extern "C" void view_forget_site(
    const wchar_t *domain,HWND list,HWND status
) {
    auto cookies=cookie_manager();

    if(!cookies)return;

    std::wstring selected=domain;

    cookies->GetCookies(L"",
        Callback<ICoreWebView2GetCookiesCompletedHandler>(
            [cookies,selected,list,status](
                HRESULT hr,ICoreWebView2CookieList *items
            )->HRESULT {

                if(FAILED(hr)||!items)return S_OK;

                UINT count=0;
                items->get_Count(&count);

                for(UINT i=0;i<count;++i) {
                    ComPtr<ICoreWebView2Cookie> cookie;

                    if(FAILED(items->GetValueAtIndex(i,&cookie)))
                        continue;

                    LPWSTR domain=nullptr;

                    if(SUCCEEDED(cookie->get_Domain(&domain))&&domain) {
                        if(selected==domain)
                            cookies->DeleteCookie(cookie.Get());

                        CoTaskMemFree(domain);
                    }
                }

                if(IsWindow(list))
                    view_list_sites(list,status);

                return S_OK;
            }).Get());
}

extern "C" void view_clear_saved_data(
    int kind,HWND list,HWND status
) {
    auto tab=ready_tab();
    auto profile=get_profile(tab);

    if(!profile) {
        status_text(status,L"Browser profile is not ready.");
        return;
    }

    ComPtr<ICoreWebView2Profile2> v2;

    if(FAILED(profile.As(&v2))) {
        status_text(status,L"This runtime does not support data management.");
        return;
    }

    COREWEBVIEW2_BROWSING_DATA_KINDS flags=
        kind==1
        ? COREWEBVIEW2_BROWSING_DATA_KINDS_PASSWORD_AUTOSAVE
        : COREWEBVIEW2_BROWSING_DATA_KINDS_ALL_SITE;

    status_text(status,L"Clearing selected data...");

    HRESULT result=v2->ClearBrowsingData(flags,

        Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>(
            [kind,list,status](HRESULT hr)->HRESULT {

                status_text(status,SUCCEEDED(hr)?
                    L"Selected data cleared.":
                    L"Unable to clear selected data.");

                if(kind==2 && SUCCEEDED(hr) && IsWindow(list))
                    view_list_sites(list,status);

                return S_OK;
            }).Get());

    if(FAILED(result))
        status_text(status,L"Unable to begin data cleanup.");
}


// SWV_LOGIN_SUGGESTIONS_V3
namespace swv_login {

static bool active(
    ICoreWebView2* web,
    HWND host,
    bool checkPointer
) {
    auto tab = current();

    if (
        !tab ||
        !tab->web ||
        tab->web.Get() != web ||
        !tab->controller ||
        !IsWindow(host)
    ) return false;

    HWND foreground = GetForegroundWindow();

    if (foreground != GetAncestor(host, GA_ROOT))
        return false;

    BOOL visible = FALSE;

    if (
        FAILED(tab->controller->get_IsVisible(
            &visible
        )) ||
        !visible
    ) return false;

    if (!checkPointer)
        return true;

    RECT bounds{};
    POINT point{};

    if (FAILED(tab->controller->get_Bounds(
        &bounds
    ))) return false;

    if (!GetCursorPos(&point))
        return false;

    ScreenToClient(host, &point);

    return PtInRect(&bounds, point) != FALSE;
}

}
'@
$before['src/accounts.cpp']='29B1E29D6C23D4FF31ACA1F37289B8B466A6D65EB718294782110F6C57DA686A'
$payload['src/accounts.cpp']=@'
#include "swv_vault_ui.h"
#include "vault_origin.hpp"
#include <cstring>
#include <windows.h>
#include <objbase.h>
#include <wincred.h>
#include <string>
#include <vector>
#include "ui.h"

struct Entry {
    std::wstring target;
    std::wstring site;
    std::wstring username;
};

static HWND manager=nullptr;
static HWND vaultList=nullptr;
static HWND siteList=nullptr;
static HWND website=nullptr;
static HWND username=nullptr;
static HWND password=nullptr;
static HWND status=nullptr;

static HFONT font=nullptr;
static HBRUSH bgBrush=nullptr;
static HBRUSH fieldBrush=nullptr;

static COLORREF bg,field,fg,edge,accent;
static int dpi=96;
static int selected=-1;
static bool revealed=false;

static std::vector<Entry> entries;

enum {
    ID_VAULT=100,
    ID_SITE,
    ID_USER,
    ID_PASSWORD,
    ID_NEW,
    ID_SAVE,
    ID_REVEAL,
    ID_DELETE,
    ID_REFRESH,
    ID_REMOVE_SITE,
    ID_CLEAR_SITES,
    ID_CLEAR_ENGINE,
    ID_IMPORT_CSV,
    ID_CLOSE
};

static int S(int size) {
    return MulDiv(size,dpi,96);
}

static void note(const wchar_t *text) {
    if(status)SetWindowTextW(status,text);
}

static void mask() {
    revealed=false;

    SendMessageW(password,EM_SETPASSWORDCHAR,L'*',0);
    InvalidateRect(password,nullptr,TRUE);
}

static void blank_form() {
    selected=-1;

    SendMessageW(vaultList,LB_SETCURSEL,-1,0);

    SetWindowTextW(website,L"");
    SetWindowTextW(username,L"");
    SetWindowTextW(password,L"");

    mask();
}

static void reload_vault() {
    entries.clear();

    SendMessageW(vaultList,LB_RESETCONTENT,0,0);

    DWORD count=0;
    PCREDENTIALW *credentials=nullptr;

    if(CredEnumerateW(L"SearchWV/Vault/*",0,&count,&credentials)) {
        for(DWORD i=0;i<count;++i) {
            PCREDENTIALW c=credentials[i];

            if(!c||c->Type!=CRED_TYPE_GENERIC)
                continue;

            Entry e;

            e.target=c->TargetName?c->TargetName:L"";
            e.site=c->Comment?c->Comment:L"";
            e.username=c->UserName?c->UserName:L"";

            std::wstring label=e.site+L"  |  "+e.username;

            SendMessageW(vaultList,LB_ADDSTRING,0,
                (LPARAM)label.c_str());

            entries.push_back(e);
            if(c->CredentialBlob)SecureZeroMemory(c->CredentialBlob,c->CredentialBlobSize);
        }

        CredFree(credentials);
    }

    blank_form();
}

static void load_selection() {
    LRESULT index=SendMessageW(vaultList,LB_GETCURSEL,0,0);

    if(index==LB_ERR || index<0 ||
        (size_t)index>=entries.size())return;

    selected=(int)index;

    const auto &e=entries[selected];

    SetWindowTextW(website,e.site.c_str());
    SetWindowTextW(username,e.username.c_str());
    SetWindowTextW(password,L"");

    mask();
    note(L"Enter a replacement password or use Show / hide to inspect the saved value.");
}

#include "vault_import.inc"
static void save_entry() {
    wchar_t site[256]={0};
    wchar_t user[256]={0};
    wchar_t secret[513]={0};

    GetWindowTextW(website,site,256);
    GetWindowTextW(username,user,256);
    GetWindowTextW(password,secret,513);

    if(!site[0]||!user[0]) {
        note(L"Enter a website and username.");
        SecureZeroMemory(secret,sizeof(secret));
        return;
    }

    std::wstring normalized=swv_login::origin_of(site);
    if(normalized.empty()||normalized.size()>255) {
        note(L"Enter an HTTPS address, including https://");
        SecureZeroMemory(secret,sizeof(secret));return;
    }
    wcscpy_s(site,normalized.c_str());
    int match=-1;
    for(size_t i=0;i<entries.size();++i){
        if(entries[i].username==user && swv_login::origin_of(entries[i].site.c_str())==normalized){
            if(match!=-1 && selected<0){
                note(L"Multiple matches. Select the account to edit.");
                SecureZeroMemory(secret,sizeof(secret));return;
            }
            match=int(i);
        }
    }
    if(selected>=0 && match>=0 && selected!=match){
        note(L"That account already exists. Select it first.");
        SecureZeroMemory(secret,sizeof(secret));return;
    }
    int destination=selected>=0?selected:match;
    if(selected<0 && !secret[0]){
        note(L"Enter a password.");SecureZeroMemory(secret,sizeof(secret));return;
    }
    if(destination>=0 && swv_login::origin_of(entries[destination].site.c_str())!=normalized){
        note(L"Use New to create an account for another website.");
        SecureZeroMemory(secret,sizeof(secret));return;
    }
    std::wstring prompt=destination>=0?L"Update the saved password?":L"Save this password?";
    prompt+=L"\r\n\r\n"+normalized+L"\r\n"+user;
    std::wstring target=destination>=0?entries[destination].target:L"";
    if(swvp_dialog(manager,prompt.c_str(),L"Search WV",MB_YESNO)!=IDYES||!IsWindow(manager)){
        SecureZeroMemory(secret,sizeof(secret));return;
    }
    PCREDENTIALW previous=nullptr;

    if(destination>=0) {

        if(!secret[0])
            CredReadW(target.c_str(),CRED_TYPE_GENERIC,0,&previous);
    } else {
        GUID guid={};
        wchar_t id[64]={0};

        if(FAILED(CoCreateGuid(&guid))||
            !StringFromGUID2(guid,id,64)) {
            SecureZeroMemory(secret,sizeof(secret));
            note(L"Unable to create credential.");
            return;
        }

        target=std::wstring(L"SearchWV/Vault/")+id;
    }

    if(!secret[0] && !previous) {
        SecureZeroMemory(secret,sizeof(secret));
        note(L"Enter a password.");
        return;
    }

    CREDENTIALW c={};

    c.Type=CRED_TYPE_GENERIC;
    c.TargetName=(LPWSTR)target.c_str();
    c.Comment=site;
    c.UserName=user;
    c.Persist=CRED_PERSIST_LOCAL_MACHINE;

    if(secret[0]) {
        c.CredentialBlob=(LPBYTE)secret;
        c.CredentialBlobSize=(DWORD)(wcslen(secret)*sizeof(wchar_t));
    } else {
        c.CredentialBlob=previous->CredentialBlob;
        c.CredentialBlobSize=previous->CredentialBlobSize;
    }

    BOOL saved=CredWriteW(&c,0);

    SecureZeroMemory(secret,sizeof(secret));

    if(previous){if(previous->CredentialBlob)SecureZeroMemory(previous->CredentialBlob,previous->CredentialBlobSize);CredFree(previous);}

    SetWindowTextW(password,L"");

    if(saved) {
        reload_vault();
        note(L"Credential saved in Windows Credential Manager.");
    } else {
        note(L"Windows could not save the credential.");
    }
}

static void reveal_entry() {
    if(revealed) {
        mask();
        return;
    }

    if(GetWindowTextLengthW(password)==0 &&
        selected>=0 && (size_t)selected<entries.size()) {

        PCREDENTIALW c=nullptr;

        if(!CredReadW(entries[selected].target.c_str(),
            CRED_TYPE_GENERIC,0,&c)) {
            note(L"Unable to read password.");
            return;
        }

        wchar_t secret[513]={0};

        size_t chars=c->CredentialBlobSize/sizeof(wchar_t);

        if(chars>512)chars=512;

        memcpy(secret,c->CredentialBlob,chars*sizeof(wchar_t));

        SetWindowTextW(password,secret);

        SecureZeroMemory(secret,sizeof(secret));
        if(c->CredentialBlob)SecureZeroMemory(c->CredentialBlob,c->CredentialBlobSize);
        CredFree(c);
    }

    revealed=true;

    SendMessageW(password,EM_SETPASSWORDCHAR,0,0);
    InvalidateRect(password,nullptr,TRUE);
}

static void delete_entry() {
    if(selected<0||(size_t)selected>=entries.size())return;

    if(swvp_dialog(manager,L"Delete this saved credential?",
        L"Search WV",MB_YESNO|MB_ICONQUESTION)!=IDYES)return;

    if(CredDeleteW(entries[selected].target.c_str(),
        CRED_TYPE_GENERIC,0)) {
        reload_vault();
        note(L"Credential deleted.");
    } else {
        note(L"Unable to delete credential.");
    }
}

static HWND control(const wchar_t *type,const wchar_t *label,
    DWORD style,int id,int x,int y,int w,int h) {

    HWND item=swvp_create(
        0,type,label,WS_CHILD|WS_VISIBLE|style,
        S(x),S(y),S(w),S(h),manager,
        (HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);

    SendMessageW(item,WM_SETFONT,(WPARAM)font,TRUE);

    return item;
}

static void button(const wchar_t *label,int id,
    int x,int y,int w,int h=34) {

    control(L"BUTTON",label,WS_TABSTOP|BS_OWNERDRAW,
        id,x,y,w,h);
}

static LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    switch(msg) {
    case WM_ERASEBKGND: {
        RECT r;
        GetClientRect(hwnd,&r);
        FillRect((HDC)wp,&r,bgBrush);
        return 1;
    }

    case WM_CTLCOLORSTATIC:
        SetTextColor((HDC)wp,fg);
        SetBkColor((HDC)wp,bg);
        return (LRESULT)bgBrush;

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
        SetTextColor((HDC)wp,fg);
        SetBkColor((HDC)wp,field);
        return (LRESULT)fieldBrush;

    case WM_DRAWITEM: {
        auto d=(DRAWITEMSTRUCT*)lp;

        if(d->CtlType!=ODT_BUTTON)break;

        COLORREF fill=(d->itemState&ODS_SELECTED)?accent:field;

        HBRUSH b=CreateSolidBrush(fill);
        HPEN p=CreatePen(PS_SOLID,1,edge);

        HGDIOBJ oldB=SelectObject(d->hDC,b);
        HGDIOBJ oldP=SelectObject(d->hDC,p);

        RoundRect(d->hDC,
            d->rcItem.left,d->rcItem.top,
            d->rcItem.right,d->rcItem.bottom,9,9);

        SelectObject(d->hDC,oldB);
        SelectObject(d->hDC,oldP);

        DeleteObject(b);
        DeleteObject(p);

        wchar_t label[128]={0};
        GetWindowTextW(d->hwndItem,label,128);

        SetBkMode(d->hDC,TRANSPARENT);
        SetTextColor(d->hDC,fg);

        RECT r=d->rcItem;

        DrawTextW(d->hDC,label,-1,&r,
            DT_CENTER|DT_SINGLELINE|DT_VCENTER);

        return TRUE;
    }

    case WM_COMMAND:
        switch(LOWORD(wp)) {
        case ID_VAULT:
            if(HIWORD(wp)==LBN_SELCHANGE)load_selection();
            return 0;

        case ID_NEW:
            blank_form();
            SetFocus(website);
            return 0;

        case ID_IMPORT_CSV: vault_import::run();return 0;
        case ID_SAVE:
            save_entry();
            return 0;

        case ID_REVEAL:
            reveal_entry();
            return 0;

        case ID_DELETE:
            delete_entry();
            return 0;

        case ID_REFRESH:
            view_list_sites(siteList,status);
            return 0;

        case ID_REMOVE_SITE: {
            LRESULT i=SendMessageW(siteList,LB_GETCURSEL,0,0);

            if(i==LB_ERR) {
                note(L"Select a website first.");
                return 0;
            }

            LRESULT length=SendMessageW(siteList,LB_GETTEXTLEN,i,0);

            if(length<1||length>4096)return 0;

            std::vector<wchar_t> domain((size_t)length+1);

            SendMessageW(siteList,LB_GETTEXT,i,
                (LPARAM)domain.data());

            if(swvp_dialog(hwnd,
                L"Remove cookies for this domain? You may be signed out.",
                L"Search WV",MB_YESNO|MB_ICONQUESTION)==IDYES)
                view_forget_site(domain.data(),siteList,status);

            return 0;
        }

        case ID_CLEAR_SITES:
            if(swvp_dialog(hwnd,
                L"Clear all website cookies and site storage? This may sign you out of every website.",
                L"Search WV",MB_YESNO|MB_ICONWARNING)==IDYES)
                view_clear_saved_data(2,siteList,status);

            return 0;

        case ID_CLEAR_ENGINE:
            if(swvp_dialog(hwnd,
                L"Delete all passwords saved by WebView2's automatic password manager?",
                L"Search WV",MB_YESNO|MB_ICONWARNING)==IDYES)
                view_clear_saved_data(1,siteList,status);

            return 0;

        case ID_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        }

        break;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if(password)SetWindowTextW(password,L"");

        manager=nullptr;
        vaultList=nullptr;
        siteList=nullptr;
        password=nullptr;

        entries.clear();

        if(font)DeleteObject(font);
        if(bgBrush)DeleteObject(bgBrush);
        if(fieldBrush)DeleteObject(fieldBrush);

        font=nullptr;
        bgBrush=nullptr;
        fieldBrush=nullptr;

        return 0;
    }

    return DefWindowProcW(hwnd,msg,wp,lp);
}

extern "C" void accounts_open(HWND owner,BOOL dark) {
    if(manager&&IsWindow(manager)) {
        SetForegroundWindow(manager);
        return;
    }

    dpi=GetDpiForWindow(owner);
    if(!dpi)dpi=96;

    bg=dark?RGB(12,17,20):RGB(245,247,248);
    field=dark?RGB(25,34,38):RGB(255,255,255);
    fg=dark?RGB(220,230,232):RGB(27,39,43);
    edge=dark?RGB(39,49,54):RGB(216,224,226);
    accent=dark?RGB(31,57,54):RGB(218,239,232);

    bgBrush=CreateSolidBrush(bg);
    fieldBrush=CreateSolidBrush(field);

    font=CreateFontW(-S(14),0,0,0,FW_NORMAL,
        0,0,0,DEFAULT_CHARSET,0,0,
        CLEARTYPE_QUALITY,0,L"Segoe UI");

    HINSTANCE instance=GetModuleHandleW(nullptr);

    WNDCLASSW wc={};

    wc.lpfnWndProc=proc;
    wc.hInstance=instance;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.lpszClassName=L"SearchWV.Accounts";

    RegisterClassW(&wc);

    RECT ownerRect;
    GetWindowRect(owner,&ownerRect);

    int w=S(920),h=S(610);

    manager=swvp_create(
        WS_EX_TOOLWINDOW,
        wc.lpszClassName,
        L"Search WV - Passwords & accounts",
        WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU,
        ownerRect.left+(ownerRect.right-ownerRect.left-w)/2,
        ownerRect.top+(ownerRect.bottom-ownerRect.top-h)/2,
        w,h,owner,nullptr,instance,nullptr);

    if(!manager)return;

    control(L"STATIC",L"Password vault",0,0,18,15,420,25);

    vaultList=control(L"LISTBOX",L"",
        WS_BORDER|WS_VSCROLL|WS_TABSTOP|LBS_NOTIFY,
        ID_VAULT,18,44,420,150);

    control(L"STATIC",L"Website (https://...)",0,0,18,204,420,22);
    website=control(L"EDIT",L"",
        WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL,
        ID_SITE,18,228,420,29);

    control(L"STATIC",L"Username or email",0,0,18,267,420,22);
    username=control(L"EDIT",L"",
        WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL,
        ID_USER,18,290,420,29);

    control(L"STATIC",L"Password",0,0,18,328,420,22);
    password=control(L"EDIT",L"",
        WS_BORDER|WS_TABSTOP|ES_PASSWORD|ES_AUTOHSCROLL,
        ID_PASSWORD,18,351,420,29);

    SendMessageW(website,EM_SETLIMITTEXT,255,0);
    SendMessageW(username,EM_SETLIMITTEXT,255,0);
    SendMessageW(password,EM_SETLIMITTEXT,512,0);

    button(L"New",ID_NEW,18,392,98);
    button(L"Save",ID_SAVE,124,392,98);
    button(L"Show / hide",ID_REVEAL,230,392,106);
    button(L"Delete",ID_DELETE,344,392,94);

    button(L"Import Chrome or LibreWolf CSV",ID_IMPORT_CSV,18,437,420);

    control(L"STATIC",L"Sites with saved cookies",
        0,0,455,15,420,25);

    siteList=control(L"LISTBOX",L"",
        WS_BORDER|WS_VSCROLL|WS_TABSTOP|LBS_NOTIFY,
        0,455,44,420,240);

    button(L"Refresh",ID_REFRESH,455,295,140);
    button(L"Remove selected cookies",ID_REMOVE_SITE,605,295,270);

    button(L"Clear all website data",ID_CLEAR_SITES,455,341,420);

    control(L"STATIC",L"Previously saved WebView2 data",
        0,0,455,390,420,28);

    button(L"Clear all WebView2 saved passwords",
        ID_CLEAR_ENGINE,455,423,420);

    control(L"STATIC",
        L"Website cookies do not prove an account is currently signed in.",
        0,0,455,465,420,40);

    status=control(L"STATIC",L"Ready",
        0,0,18,512,700,35);

    button(L"Close",ID_CLOSE,755,512,120);

    reload_vault();
    view_list_sites(siteList,status);

    ShowWindow(manager,SW_SHOW);
}

extern "C" void accounts_close(void) {
    if(manager&&IsWindow(manager))
        DestroyWindow(manager);
}

extern "C" BOOL accounts_message(MSG *msg) {
    return manager&&IsWindow(manager)
        ? IsDialogMessageW(manager,msg):FALSE;
}

extern "C" BOOL swv_dark_mode(void);
extern "C" void swv_offer_login(HWND owner,const wchar_t* origin,BOOL ask) {
    if(!IsWindow(owner)||manager||!origin||!*origin)return;
    std::wstring site(origin);
    if(swv_login::origin_of(origin)!=site||site.size()>255)return;
    bool known=false;
    DWORD n=0; PCREDENTIALW* rows=nullptr;
    if(CredEnumerateW(L"SearchWV/Vault/*",0,&n,&rows)){
        for(DWORD i=0;i<n;i++){
            auto c=rows[i];
            if(c->Comment&&swv_login::origin_of(c->Comment)==site)known=true;
            if(c->CredentialBlob)SecureZeroMemory(c->CredentialBlob,c->CredentialBlobSize);
        }
        CredFree(rows);
    }
    if(ask){
        std::wstring q=site+L"\r\n\r\nOpen the Search WV vault to enter your login? Only continue if sign-in succeeded.";
        if(swvp_dialog(owner,q.c_str(),known?L"Update a login?":L"Save a login?",MB_YESNO)!=IDYES)return;
    }
    if(!IsWindow(owner))return;
    accounts_open(owner,swv_dark_mode());
    if(!manager)return;
    SetWindowTextW(website,site.c_str());
    SetFocus(username);
    note(L"Enter your username and password. Save updates the same site and username.");
}
'@
$before['src/login_suggestions.h']='D4DFF4DBB9FC614A08EB02B4BA1F2B7193C5EFF1FE4A3C7D877586C582BF5B7B'
$payload['src/login_suggestions.h']=@'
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
        if (!visible(target) || !safeForm(target))
            return null;

        const fields = Array.from(
            document.querySelectorAll('input')
        ).filter(el =>
            el.form === target.form && visible(el)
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
                usernames.filter(
                    el => fields.indexOf(el) <
                          fields.indexOf(target)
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
'@
$payload['src/login_save.h']=@'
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
'@
$payload['src/vault_csv.hpp']=@'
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
'@
$payload['src/vault_import.inc']=@'
// UTF-8 export files only. Never inspect browser profiles.
#include <shobjidl.h>
#include <wrl.h>
#include <set>
#include <utility>
#include "vault_csv.hpp"
namespace vault_import {
using namespace Microsoft::WRL;
using namespace std;
struct Buffer {
 vector<char> raw;
 wstring wide;
 ~Buffer(){
  if(!raw.empty())SecureZeroMemory(raw.data(),raw.size());
  if(!wide.empty())SecureZeroMemory(wide.data(),wide.size()*sizeof(wchar_t));
 }
};
struct Row {
 vector<wstring> fields;
 ~Row(){for(auto& f:fields)if(!f.empty())SecureZeroMemory(f.data(),f.size()*sizeof(wchar_t));}
};
static bool load(Buffer& b) {
 ComPtr<IFileOpenDialog> d;
 if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(d.GetAddressOf())))){
  note(L"Cannot open the file picker."); return false;
 }
 COMDLG_FILTERSPEC filter={L"Chrome / LibreWolf CSV",L"*.csv"};
 d->SetFileTypes(1,&filter);
 d->SetTitle(L"Import a password export from Chrome or LibreWolf");
 FILEOPENDIALOGOPTIONS flags{};
 d->GetOptions(&flags);
 d->SetOptions(flags|FOS_FORCEFILESYSTEM|FOS_FILEMUSTEXIST|FOS_DONTADDTORECENT);
 if(FAILED(d->Show(manager)))return false;
 ComPtr<IShellItem> item; PWSTR path=nullptr;
 if(FAILED(d->GetResult(&item))||FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&path)))return false;
 HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 CoTaskMemFree(path);
 if(file==INVALID_HANDLE_VALUE){note(L"Could not read export.");return false;}
 LARGE_INTEGER n{}; DWORD got=0;
 bool ok=GetFileSizeEx(file,&n)&&n.QuadPart>0&&n.QuadPart<=16777216;
 if(ok){
  b.raw.resize(size_t(n.QuadPart));
  ok=ReadFile(file,b.raw.data(),DWORD(b.raw.size()),&got,nullptr)&&got==b.raw.size();
 }
 CloseHandle(file);
 if(!ok){note(L"Select a nonempty CSV file up to 16 MB.");return false;}
 int len=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,b.raw.data(),int(got),nullptr,0);
 b.wide.resize(len);
 if(!len||!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,b.raw.data(),int(got),b.wide.data(),len)
    || b.wide.find(wchar_t(0))!=wstring::npos){note(L"Invalid UTF-8 export.");return false;}
 return true;
}
static bool put(wstring& site,wstring& user,wstring& secret) {
 GUID guid{}; wchar_t id[64]{};
 if(FAILED(CoCreateGuid(&guid))||!StringFromGUID2(guid,id,64))return false;
 wstring target=wstring(L"SearchWV/Vault/")+id;
 CREDENTIALW c{};
 c.Type=CRED_TYPE_GENERIC;c.Persist=CRED_PERSIST_LOCAL_MACHINE;
 c.TargetName=target.data();c.Comment=site.data();c.UserName=user.data();
 c.CredentialBlob=reinterpret_cast<LPBYTE>(secret.data());
 c.CredentialBlobSize=DWORD(secret.size()*sizeof(wchar_t));
 return CredWriteW(&c,0)!=FALSE;
}
static void run(){
 if(!manager)return;
 Buffer b; if(!load(b))return;
 size_t pos=b.wide.front()==0xfeff?1:0;
 Row head;
 if(!vault_csv::row(b.wide,pos,head.fields)){note(L"Invalid CSV header.");return;}
 int url=-1,user=-1,pass=-1;
 for(int i=0;i<int(head.fields.size());i++){
  auto& key=head.fields[i];
  if(!_wcsicmp(key.c_str(),L"url"))url=i;
  if(!_wcsicmp(key.c_str(),L"username"))user=i;
  if(!_wcsicmp(key.c_str(),L"password"))pass=i;
 }
 if(url<0||user<0||pass<0){note(L"CSV needs url, username and password columns.");return;}
 size_t start=pos;
 while(pos<b.wide.size()){
  Row r;
  if(!vault_csv::row(b.wide,pos,r.fields)){note(L"Malformed CSV. Nothing imported.");return;}
 }
 if(swvp_dialog(manager,L"Import HTTPS logins into Search WV? Existing accounts will be skipped. The original CSV contains readable passwords. Delete it after checking your import.",L"Import passwords",MB_YESNO)!=IDYES||!IsWindow(manager))return;
 set<pair<wstring,wstring>> seen;
 DWORD count=0; PCREDENTIALW* all=nullptr;
 if(CredEnumerateW(L"SearchWV/Vault/*",0,&count,&all)){
  for(DWORD i=0;i<count;i++){
   auto e=all[i];
   if(e->Type==CRED_TYPE_GENERIC&&e->Comment&&e->UserName)
    seen.emplace(swv_login::origin_of(e->Comment),e->UserName);
   if(e->CredentialBlob)SecureZeroMemory(e->CredentialBlob,e->CredentialBlobSize);
  }
  CredFree(all);
 }else if(GetLastError()!=ERROR_NOT_FOUND){note(L"Vault unavailable. Nothing imported.");return;}
 int saved=0,duplicate=0,invalid=0,failed=0;
 pos=start;
 while(pos<b.wide.size()){
  Row r;
  if(!vault_csv::row(b.wide,pos,r.fields))break;
  auto& f=r.fields;
  if(f.size()!=head.fields.size()){++invalid;continue;}
  auto site=swv_login::origin_of(f[url].c_str());
  auto& u=f[user];auto& s=f[pass];
  if(site.empty()||site.size()>255||u.empty()||u.size()>255||s.empty()||s.size()>512||
     u.find_first_of(L"\r\n")!=wstring::npos){++invalid;continue;}
  if(seen.count({site,u})){++duplicate;continue;}
  if(put(site,u,s)){seen.emplace(site,u);++saved;}else ++failed;
 }
 reload_vault();
 auto summary=L"Imported "+to_wstring(saved)+L"    Existing "+to_wstring(duplicate)+L"    Unsupported "+to_wstring(invalid)+L"    Failed "+to_wstring(failed);
 note(summary.c_str());
}
}
'@
$payload['src/vault_origin.hpp']=@'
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
'@
$before['src/swv_vault_ui.h']='F3CA053EA3E1942369A187C603B8499DFFB17AE1929116B3D632D8AFCBFE86AB'
$payload['src/swv_vault_ui.h']=@'
#pragma once

#include <windows.h>

int swvp_dialog(
    HWND owner,
    LPCWSTR message,
    LPCWSTR title,
    UINT flags
);

UINT WINAPI swvp_picker(
    HMENU menu,
    UINT flags,
    int x,
    int y,
    HWND owner,
    LPTPMPARAMS params
);

HWND WINAPI swvp_create(
    DWORD exStyle,
    LPCWSTR className,
    LPCWSTR title,
    DWORD style,
    int x,
    int y,
    int width,
    int height,
    HWND parent,
    HMENU menu,
    HINSTANCE instance,
    LPVOID parameter
);
'@
$before['src/swv_vault_ui.cpp']='7D7063CF046707719AF10850B627BB81A566CBBF5C8CDBB9EAB4DD40F7F472C4'
$payload['src/swv_vault_ui.cpp']=@'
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

static void initialize() {
    static ULONG_PTR token = [] {
        ULONG_PTR t = 0;
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(
            &t,&input,nullptr
        );
        return t;
    }();

    (void)token;
}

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
    initialize();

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

int swvp_dialog(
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

UINT WINAPI swvp_picker(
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

HWND WINAPI swvp_create(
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
        swvp::initialize();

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
'@
$before['src/swv_vault_icons.inc']='8843BB1988F7B8A722D8245F78E84F53B4CC2629A30B84C5E78B8E543745FEF7'
$payload['src/swv_vault_icons.inc']=@'
static void vaultIcon(
    HDC dc,int id,int x,int y,
    int size,COLORREF tint
) {
    using namespace Gdiplus;

    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);

    float s = size/24.0f;

    Pen pen(
        Color(
            255,GetRValue(tint),
            GetGValue(tint),GetBValue(tint)
        ),
        s*1.8f
    );

    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);

    switch(id) {
case 0: {
{ PointF pts[] = {
PointF(x+s*14,y+s*9),
PointF(x+s*13,y+s*6),
PointF(x+s*10,y+s*4),
PointF(x+s*6,y+s*4),
PointF(x+s*3,y+s*7),
PointF(x+s*3,y+s*11),
PointF(x+s*6,y+s*14),
PointF(x+s*10,y+s*14),
PointF(x+s*13,y+s*12),
PointF(x+s*14,y+s*9),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*12,y+s*13),
PointF(x+s*20,y+s*21),
PointF(x+s*22,y+s*19),
PointF(x+s*19,y+s*16),
PointF(x+s*17,y+s*16),
PointF(x+s*17,y+s*14),
PointF(x+s*15,y+s*14),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*6,y+s*8),
PointF(x+s*7,y+s*7),
PointF(x+s*8,y+s*8),
PointF(x+s*7,y+s*9),
PointF(x+s*6,y+s*8),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 1: {
{ PointF pts[] = {
PointF(x+s*12,y+s*3),
PointF(x+s*9,y+s*4),
PointF(x+s*8,y+s*7),
PointF(x+s*9,y+s*10),
PointF(x+s*12,y+s*11),
PointF(x+s*15,y+s*10),
PointF(x+s*16,y+s*7),
PointF(x+s*15,y+s*4),
PointF(x+s*12,y+s*3),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*4,y+s*21),
PointF(x+s*4,y+s*18),
PointF(x+s*6,y+s*15),
PointF(x+s*9,y+s*14),
PointF(x+s*15,y+s*14),
PointF(x+s*18,y+s*15),
PointF(x+s*20,y+s*18),
PointF(x+s*20,y+s*21),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 2: {
{ PointF pts[] = {
PointF(x+s*6,y+s*6),
PointF(x+s*18,y+s*18),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*18,y+s*6),
PointF(x+s*6,y+s*18),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 3: {
{ PointF pts[] = {
PointF(x+s*9,y+s*5),
PointF(x+s*16,y+s*12),
PointF(x+s*9,y+s*19),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 4: {
{ PointF pts[] = {
PointF(x+s*5,y+s*10),
PointF(x+s*19,y+s*10),
PointF(x+s*19,y+s*21),
PointF(x+s*5,y+s*21),
PointF(x+s*5,y+s*10),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*8,y+s*10),
PointF(x+s*8,y+s*7),
PointF(x+s*9,y+s*4),
PointF(x+s*12,y+s*3),
PointF(x+s*15,y+s*4),
PointF(x+s*16,y+s*7),
PointF(x+s*16,y+s*10),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*12,y+s*14),
PointF(x+s*12,y+s*17),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 5: {
{ PointF pts[] = {
PointF(x+s*4,y+s*12),
PointF(x+s*9,y+s*17),
PointF(x+s*20,y+s*6),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 6: {
{ PointF pts[] = {
PointF(x+s*4,y+s*6),
PointF(x+s*20,y+s*6),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*9,y+s*6),
PointF(x+s*9,y+s*3),
PointF(x+s*15,y+s*3),
PointF(x+s*15,y+s*6),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*6,y+s*7),
PointF(x+s*7,y+s*21),
PointF(x+s*17,y+s*21),
PointF(x+s*18,y+s*7),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*10,y+s*10),
PointF(x+s*10,y+s*17),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*14,y+s*10),
PointF(x+s*14,y+s*17),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 7: {
{ PointF pts[] = {
PointF(x+s*2,y+s*12),
PointF(x+s*5,y+s*8),
PointF(x+s*9,y+s*6),
PointF(x+s*15,y+s*6),
PointF(x+s*19,y+s*8),
PointF(x+s*22,y+s*12),
PointF(x+s*19,y+s*16),
PointF(x+s*15,y+s*18),
PointF(x+s*9,y+s*18),
PointF(x+s*5,y+s*16),
PointF(x+s*2,y+s*12),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*12,y+s*9),
PointF(x+s*9,y+s*12),
PointF(x+s*12,y+s*15),
PointF(x+s*15,y+s*12),
PointF(x+s*12,y+s*9),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 8: {
{ PointF pts[] = {
PointF(x+s*12,y+s*5),
PointF(x+s*12,y+s*19),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*5,y+s*12),
PointF(x+s*19,y+s*12),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
} }
'@
$before['src/ui.h']='33F9A9332E1A5477A269C532B4A77DEE7A15FCE64A4A4ADD9C48240E13371F2A'
$payload['src/ui.h']=@'
#pragma once
#include <windows.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SVG_BACK, SVG_FORWARD, SVG_RELOAD, SVG_HOME,
    SVG_SEARCH, SVG_DOWNLOAD, SVG_SETTINGS,
    SVG_MINIMIZE, SVG_MAXIMIZE, SVG_RESTORE, SVG_CLOSE,
    SVG_FOLDER, SVG_CHECK, SVG_SYSTEM, SVG_LIGHT, SVG_DARK, SVG_PLUS
};

enum {
    A_NONE, A_BACK, A_FORWARD, A_RELOAD, A_HOME,
    A_DOWNLOAD, A_SETTINGS, A_MINIMIZE, A_MAXIMIZE, A_CLOSE,
    A_SYSTEM, A_LIGHT, A_DARK, A_GOOGLE, A_DDG,
    A_FOLDER, A_RESET, A_FOCUS, A_NEW_TAB, A_CLOSE_TAB, A_NEXT_TAB, A_PREV_TAB, A_ACCOUNTS, A_COUNT
};

#define SWV_ACTION (WM_APP + 10)
#define SWV_ERROR      (WM_APP + 11)
#define SWV_CLOSED     (WM_APP + 12)
#define SWV_TAB_CLOSED (WM_APP + 13)
#define SWV_CLOSE_TIMER 981

void svg_init(void);
void svg_shutdown(void);
void svg_draw(HDC dc, int icon, int x, int y, int size, COLORREF color);
BOOL svg_logo(HDC dc, int x, int y, int size);

BOOL view_create(HWND parent, const wchar_t *home);
void view_close(void);
void view_resize(RECT bounds);
void view_visible(BOOL visible);
void view_navigate(const wchar_t *url);
void view_back(void);
void view_forward(void);
void view_reload(void);
void view_focus(void);
void view_preferences(int theme, const wchar_t *folder);
void view_downloads(void);
BOOL view_choose_folder(HWND owner, wchar_t *result, DWORD length);

void browser_source(const wchar_t *url);
void browser_tab_source(int id,const wchar_t *url);
void browser_tab_title(int id,const wchar_t *title);
int browser_popup(void);

void view_new_tab(int id,const wchar_t *url);
void view_select_tab(int id);
void view_close_tab(int id);
void view_finish_close(void);

void accounts_open(HWND owner,BOOL dark);
void accounts_close(void);
BOOL accounts_message(MSG *msg);

void view_list_sites(HWND list,HWND status);
void view_forget_site(const wchar_t *domain,HWND list,HWND status);
void view_clear_saved_data(int kind,HWND list,HWND status);

#ifdef __cplusplus
}
#endif
'@
$before['CMakeLists.txt']='798480A032528B968C72F7A4AB4E823F67661C03BE1BBAD7F87281BCA24A8DA4'
$payload['CMakeLists.txt']=@'
cmake_minimum_required(VERSION 3.24)
project(SearchWV LANGUAGES C CXX RC)

if(NOT WIN32)
    message(FATAL_ERROR "Search WV requires Windows.")
endif()

if(NOT EXISTS "${WEBVIEW2_SDK_DIR}/build/native/include/WebView2.h")
    message(FATAL_ERROR "WebView2 SDK missing.")
endif()

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/assets/search_wv.ico")
    message(FATAL_ERROR "Required search_wv.ico missing.")
endif()

find_program(GOOSE_COMPILER NAMES goose REQUIRED)

set(GOOSE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(GOOSE_C "${GOOSE_DIR}/goose_search.c")
set(GOOSE_H "${GOOSE_DIR}/goose_search.h")

add_custom_command(
    OUTPUT "${GOOSE_C}" "${GOOSE_H}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${GOOSE_DIR}"
    COMMAND "${GOOSE_COMPILER}" --standalone --header "${GOOSE_H}"
        -o "${GOOSE_C}" "${CMAKE_CURRENT_SOURCE_DIR}/src/goose/search.goose"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/goose/search.goose"
    VERBATIM
)

add_custom_target(GooseGenerated DEPENDS "${GOOSE_C}" "${GOOSE_H}")

add_executable(SearchWV WIN32
    src/app.c
    src/webview2_adapter.cpp
    src/svg_icons.cpp
    src/accounts.cpp
    src/searchwv.rc
    "${GOOSE_C}"
)

add_dependencies(SearchWV GooseGenerated)

set_target_properties(SearchWV PROPERTIES OUTPUT_NAME "Search WV")

target_compile_features(SearchWV PRIVATE c_std_11 cxx_std_17)

target_compile_definitions(SearchWV PRIVATE
    UNICODE _UNICODE
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
)

target_include_directories(SearchWV PRIVATE
    "${GOOSE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${WEBVIEW2_SDK_DIR}/build/native/include"
)

target_link_directories(SearchWV PRIVATE
    "${WEBVIEW2_SDK_DIR}/build/native/x64"
)

target_link_libraries(SearchWV PRIVATE
    WebView2LoaderStatic
    user32 gdi32 gdiplus
    ole32 oleaut32 uuid
    advapi32 shell32 shlwapi comctl32 version
)

if(MSVC)
    target_compile_options(SearchWV PRIVATE /utf-8 /O2)
    target_link_options(SearchWV PRIVATE /OPT:REF /OPT:ICF)
endif()


# SWV_LOGIN_LIBRARIES_V3
target_link_libraries(
    SearchWV PRIVATE
    advapi32
    urlmon
    oleaut32
    user32
)


# SWVD_STANDALONE_V1
target_sources(SearchWV PRIVATE
    src/swv_downloads.cpp
)

target_compile_features(SearchWV PRIVATE
    cxx_std_17
)

target_link_libraries(SearchWV PRIVATE
    gdiplus
    gdi32
    shell32
    ole32
    uuid
    user32
    advapi32
)


# SWVP_STANDALONE_UI_V1
target_sources(SearchWV PRIVATE
    src/swv_vault_ui.cpp
)

target_compile_features(SearchWV PRIVATE
    cxx_std_17
)

target_link_libraries(SearchWV PRIVATE
    gdiplus
    comctl32
    user32
    gdi32
    advapi32
)
'@

Write-Host '[1/4] Checking project and source revision...' -ForegroundColor Cyan
foreach($rel in @('build.ps1','src/swv_downloads.hpp','src/swv_downloads.cpp','src/swv_download_icons.inc','src/svg_icons.cpp','src/goose/search.goose')){
    if(!(Test-Path -LiteralPath (Join-Path $root $rel) -PathType Leaf)){throw "Missing original project dependency: $rel"}
}
$icon=Join-Path $root 'src/assets/search_wv.ico'
if(!(Test-Path -LiteralPath $icon)){
    $original=Join-Path $root 'search_wv.ico'
    if(!(Test-Path -LiteralPath $original)){throw 'Use the original Search WV project with search_wv.ico. The source-only upload excludes the icon.'}
    Copy-Item -LiteralPath $original -Destination $icon
}
$changes=@()
foreach($rel in $payload.Keys){
    $path=Join-Path $root $rel
    if(Test-Path -LiteralPath $path){
        $hash=Get-SearchWVTextHash ([IO.File]::ReadAllText($path))
        if($hash -eq (Get-SearchWVTextHash $payload[$rel])){continue}
        if($before.ContainsKey($rel) -and $hash -ne $before[$rel]){
            throw "Local edits detected in $rel. Refusing to overwrite a different project revision."
        }
        if(!$before.ContainsKey($rel)){throw "Another implementation of $rel exists. Nothing overwritten."}
    }
    $changes+=$rel
}
$backup=Join-Path $root ('patch-backups\one-vault-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Path $backup -Force | Out-Null
Write-Host "[2/4] Backing up changed files to $backup" -ForegroundColor Cyan
foreach($rel in $changes){
    $path=Join-Path $root $rel
    if(Test-Path -LiteralPath $path){
        $copy=Join-Path $backup $rel
        New-Item -ItemType Directory -Path (Split-Path $copy) -Force | Out-Null
        Copy-Item -LiteralPath $path -Destination $copy
    }
}
$written=@()
Push-Location $root
try {
    Write-Host '[3/4] Installing the shared vault and CSV importer...' -ForegroundColor Cyan
    foreach($rel in $changes){
        $path=Join-Path $root $rel
        $written+=$rel
        [IO.File]::WriteAllText($path,($payload[$rel]+"`r`n"),$utf)
        if((Get-SearchWVTextHash ([IO.File]::ReadAllText($path))) -ne (Get-SearchWVTextHash $payload[$rel])){throw "Write verification failed for $rel"}
    }
    Write-Host '[4/4] Building Search WV Release x64...' -ForegroundColor Cyan
    & (Join-Path $root 'build.ps1')
    if($LASTEXITCODE -ne 0){throw "Build returned exit code $LASTEXITCODE"}
    $exe=Get-Item -LiteralPath (Join-Path $root 'build/Release/Search WV.exe')
    Write-Host "Release ready: $($exe.FullName)" -ForegroundColor Green
    Write-Host 'Settings > Passwords & accounts > Import Chrome or LibreWolf CSV'
} catch {
    Write-Warning 'Build or installation failed. Restoring patched source files.'
    foreach($rel in $written){
        $path=Join-Path $root $rel
        $copy=Join-Path $backup $rel
        if(Test-Path -LiteralPath $copy){Copy-Item -LiteralPath $copy -Destination $path -Force}
        elseif(Test-Path -LiteralPath $path){Remove-Item -LiteralPath $path -Force}
    }
    throw
} finally {Pop-Location}
