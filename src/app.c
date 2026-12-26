#define WIN32_LEAN_AND_MEAN
#include <windows.h>
void swvd_show(HWND owner);
void swvd_shutdown(void);
#include <windowsx.h>
#include <shellapi.h>
#include <objbase.h>
#include <commctrl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdbool.h>
#include <shlobj.h>
#include "search_fallback.h"
#include "resource.h"
#include "ui.h"
#include "swv_menu.h"
#include "swv_vault_ui.h"

typedef struct {
    COLORREF bg, title, toolbar, field, card, border;
    COLORREF text, muted, accent, selected, hover;
} Palette;

static HWND window, address;
static HWND newSearch;
static HWND findBox;
static HWND historySearch;
static wchar_t historyQuery[256];
static BOOL findOpen;
static BOOL findHasQuery;
static int findMatches,findActive;
static RECT newField;
static wchar_t restoreBuffer[262144];
static wchar_t *restoreURL[32];
static int restoreCount;
static HFONT bodyFont, titleFont, headingFont;
static HBRUSH fieldBrush;
static HICON appIcon;
static Palette c;
static RECT hit[A_COUNT], field, panel;
static int dpi = 96;
static int theme = 0;
static int provider = 0;
static int hot = A_NONE, pressed = A_NONE;
#ifndef SWV_VERSION
#define SWV_VERSION L"0.1.0"
#endif
static BOOL settings = FALSE, experimental=FALSE;
static BOOL historyPage=FALSE;
enum { SEC_GENERAL, SEC_PERFORMANCE, SEC_DOWNLOADS, SEC_DATA, SEC_UPDATES, SEC_ABOUT, SEC_COUNT };
static int settingsSection=SEC_GENERAL;
static int settingsContentLeft=0;
static wchar_t settingsNotice[128];
#define SETTINGS_ROWS 28
#define SETTINGS_HEADS 10
static RECT sRow[SETTINGS_ROWS],sHead[SETTINGS_HEADS],sFoot;
static int sRowCount,sHeadCount;
#define HISTORY_LIMIT 200
static wchar_t historyURLs[HISTORY_LIMIT][8192];
static int historyCount=0;
static RECT historyClearRect,historyRowRect[HISTORY_LIMIT];
static DWORD tuning[P_COUNT]={0,2,0,1,0,0,0};
static const DWORD choices[P_COUNT]={3,3,3,2,3,2,2};
static const wchar_t *keys[P_COUNT]={L"Prewarm",L"InactiveMode",L"RecentTabs",
    L"LowMemory",L"RendererHint",L"DisableTranslate",L"DisableHints"};
static const wchar_t *labels[P_COUNT]={L"Startup",L"Background tabs",L"Recent tabs kept",
    L"Inactive memory target",L"Renderer limit",L"Translate",L"Optimization hints"};
static const wchar_t *values[P_COUNT][3]={
    {L"On demand",L"Warm engine",L"One spare"},
    {L"Keep running",L"Suspend",L"Recycle"},
    {L"None",L"One",L"Three"},
    {L"Normal",L"Low"},
    {L"Automatic",L"2 requested",L"4 requested"},
    {L"Default",L"Disable"},
    {L"Default",L"Disable"}
};
static const wchar_t *tuneDesc[P_COUNT]={
    L"When the WebView2 engine starts. On demand saves startup memory.",
    L"Keep hidden tabs running, suspend them, or recycle them.",
    L"Recent hidden tabs to keep loaded before recycling.",
    L"Low asks WebView2 to reduce memory for hidden tabs.",
    L"Experimental renderer process limit. Restart to apply.",
    L"Experimental switch that disables built-in Translate.",
    L"Experimental switch that disables optimization hints."
};
static const wchar_t *sectionNames[SEC_COUNT]={
    L"General",L"Performance",L"Downloads",L"Privacy & data",L"Updates",L"About"
};
static const int sectionIcons[SEC_COUNT]={
    SVG_SETTINGS,SVG_SYSTEM,SVG_DOWNLOAD,SVG_SHIELD,SVG_RELOAD,SVG_INFO
};
static const int sectionActions[SEC_COUNT]={
    A_NAV_GENERAL,A_NAV_PERFORMANCE,A_NAV_DOWNLOADS,A_NAV_DATA,A_NAV_UPDATES,A_NAV_ABOUT
};
static wchar_t folder[4096];

static BOOL perf_page(void){return settings&&!historyPage&&settingsSection==SEC_PERFORMANCE;}

static void swv_remove_tree(const wchar_t *path){
    if(!path||!path[0])return;
    wchar_t pattern[MAX_PATH];swprintf_s(pattern,MAX_PATH,L"%ls\\*",path);
    WIN32_FIND_DATAW fd;HANDLE h=FindFirstFileW(pattern,&fd);
    if(h==INVALID_HANDLE_VALUE){RemoveDirectoryW(path);return;}
    do{
        if(!wcscmp(fd.cFileName,L".")||!wcscmp(fd.cFileName,L".."))continue;
        wchar_t child[MAX_PATH];swprintf_s(child,MAX_PATH,L"%ls\\%ls",path,fd.cFileName);
        if(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)swv_remove_tree(child);
        else DeleteFileW(child);
    }while(FindNextFileW(h,&fd));
    FindClose(h);RemoveDirectoryW(path);
}

static void swv_clear_dependency_cache(void){
    wchar_t local[MAX_PATH];if(FAILED(SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,0,local)))return;
    wchar_t cache[MAX_PATH],legacy[MAX_PATH];
    swprintf_s(cache,MAX_PATH,L"%ls\\Search WV\\Cache",local);
    swprintf_s(legacy,MAX_PATH,L"%ls\\SearchWV-Cache",local);
    swv_remove_tree(cache);swv_remove_tree(legacy);
}

#define MAX_TABS 128
#define TAB_PICK 1000
#define TAB_CLOSE 2000

typedef struct {
    int id;
    wchar_t title[128];
    BOOL blank,busy,muted,pinned;
    HICON icon;
} TabModel;

static TabModel tabs[MAX_TABS];
static RECT tabRect[MAX_TABS];
static RECT tabCloseRect[MAX_TABS];

static int tabCount=1;
static int activeTab=0;
static int firstTab=0;
static int nextTabId=2;
static BOOL privateWindow,full;
static int scrollSettings,scrollMax;
static int layoutWidth=-1,layoutHeight=-1,layoutDpi=-1,layoutFull=-1,layoutSettings=-1,layoutSection=-1,layoutHistory=-1,layoutExperiments=-1,layoutTabCount=-1,layoutActive=-1;
static void find_show(void);
static void find_close(void);
static void find_apply(BOOL restart,BOOL backwards);
static void toggle_full(void);
static void tab_switcher_show(void);
static BOOL switch_contains(const wchar_t *text,const wchar_t *query);
static int S(int n);
static RECT R(int,int,int,int);
static void quick_layout(void){
    if(privateWindow)return;
    int w=(newField.right-newField.left-S(16))/3;
    for(int i=0;i<6;i++)if(*view_quick(i,FALSE))
        hit[A_LINK0+i]=R(newField.left+(i%3)*(w+S(8)),newField.bottom+S(52+46*(i/3)),w,S(38));
}
static WINDOWPLACEMENT placement={sizeof(WINDOWPLACEMENT)};
static LONG_PTR oldStyle;
static int dragging=-1;
static POINT dragStart;
BOOL swv_private(void){return privateWindow;}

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

// SWV_GAMING_V2
static DWORD swvMode = 4;

DWORD swv_mode_flags(void) {
    return swvMode;
}

static void swv_save_modes(void) {
    if(privateWindow)return;
    RegSetKeyValueW(
        HKEY_CURRENT_USER,
        L"Software\\Search WV",
        L"PerformanceModesV2",
        REG_DWORD,
        &swvMode,
        sizeof(swvMode)
    );
}

static void load_preferences(void) {
    DWORD swvValue=0, swvBytes=sizeof(DWORD);

    if(RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Search WV",
        L"PerformanceModesV2",
        RRF_RT_REG_DWORD,
        NULL,
        &swvValue,
        &swvBytes
    )==ERROR_SUCCESS) {
        swvMode=swvValue&7u;
    }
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

    for(int i=0;i<P_COUNT;i++) {
        DWORD v=0,n=sizeof(v);
        if(RegGetValueW(key,NULL,keys[i],RRF_RT_REG_DWORD,NULL,&v,&n)==ERROR_SUCCESS &&
           v<choices[i])tuning[i]=v;
    }
    DWORD migrated=0,migratedBytes=sizeof(migrated);
    if(RegGetValueW(key,NULL,L"BackgroundTabsV2",RRF_RT_REG_DWORD,NULL,
        &migrated,&migratedBytes)!=ERROR_SUCCESS){
        // Recycle became the default; older builds stored only Keep running/Suspend.
        tuning[P_IDLE]=2;
        if(!privateWindow){
            HKEY writeKey=NULL;
            if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Search WV",0,NULL,0,
               KEY_SET_VALUE,NULL,&writeKey,NULL)==ERROR_SUCCESS){
                DWORD mode=tuning[P_IDLE],flag=1;
                RegSetValueExW(writeKey,keys[P_IDLE],0,REG_DWORD,(BYTE*)&mode,sizeof(mode));
                RegSetValueExW(writeKey,L"BackgroundTabsV2",0,REG_DWORD,(BYTE*)&flag,sizeof(flag));
                RegCloseKey(writeKey);
            }
        }
    }
    bytes = sizeof(folder);
    DWORD type = 0;

    if (RegQueryValueExW(key, L"DownloadFolder", NULL, &type,
        (BYTE*)folder, &bytes) != ERROR_SUCCESS || type != REG_SZ)
        folder[0] = 0;

    folder[4095] = 0;
    RegCloseKey(key);
}

static void save_preferences(void) {
    if(privateWindow)return;
    HKEY key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Search WV",
        0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS)
        return;

    for(int i=0;i<P_COUNT;i++)
        RegSetValueExW(key,keys[i],0,REG_DWORD,(BYTE*)&tuning[i],sizeof(DWORD));
    DWORD a = theme, b = provider;

    RegSetValueExW(key, L"Theme", 0, REG_DWORD,
        (BYTE*)&a, sizeof(a));

    RegSetValueExW(key, L"SearchEngine", 0, REG_DWORD,
        (BYTE*)&b, sizeof(b));

    RegSetValueExW(key, L"DownloadFolder", 0, REG_SZ,
        (BYTE*)folder, (DWORD)((wcslen(folder) + 1) * sizeof(wchar_t)));

    RegCloseKey(key);
}

static void history_load(void) {
    historyCount=0;
    if(privateWindow)return;
    HKEY key=NULL;
    if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\Search WV",0,KEY_QUERY_VALUE,&key)!=ERROR_SUCCESS)return;
    DWORD bytes=0,type=0;
    if(RegQueryValueExW(key,L"History",NULL,&type,NULL,&bytes)!=ERROR_SUCCESS||type!=REG_MULTI_SZ||bytes<sizeof(wchar_t)||bytes>HISTORY_LIMIT*8192*sizeof(wchar_t)){
        RegCloseKey(key);return;
    }
    wchar_t *data=(wchar_t*)malloc(bytes+sizeof(wchar_t));
    if(!data){RegCloseKey(key);return;}
    if(RegQueryValueExW(key,L"History",NULL,&type,(BYTE*)data,&bytes)==ERROR_SUCCESS){
        data[bytes/sizeof(wchar_t)]=0;
        wchar_t *p=data;
        while(*p&&historyCount<HISTORY_LIMIT){
            wcsncpy_s(historyURLs[historyCount],8192,p,_TRUNCATE);
            historyCount++;
            p+=wcslen(p)+1;
        }
    }
    free(data);RegCloseKey(key);
}

static void history_save(void) {
    if(privateWindow)return;
    HKEY key=NULL;
    if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Search WV",0,NULL,0,KEY_SET_VALUE,NULL,&key,NULL)!=ERROR_SUCCESS)return;
    if(!historyCount){RegDeleteValueW(key,L"History");RegCloseKey(key);return;}
    size_t bytes=sizeof(wchar_t);
    for(int i=0;i<historyCount;i++)bytes+=(wcslen(historyURLs[i])+1)*sizeof(wchar_t);
    wchar_t *data=(wchar_t*)malloc(bytes);
    if(!data){RegCloseKey(key);return;}
    wchar_t *p=data;
    for(int i=0;i<historyCount;i++){size_t n=wcslen(historyURLs[i]);memcpy(p,historyURLs[i],(n+1)*sizeof(wchar_t));p+=n+1;}
    *p=0;
    RegSetValueExW(key,L"History",0,REG_MULTI_SZ,(const BYTE*)data,(DWORD)(bytes));
    free(data);RegCloseKey(key);
}

static void history_record(const wchar_t *url) {
    if(privateWindow||!url||(!wcsncmp(url,L"https://",8)?(wcslen(url)<=8):(!wcsncmp(url,L"http://",7)?(wcslen(url)<=7):TRUE)))return;
    for(int i=0;i<historyCount;i++){
        if(!_wcsicmp(historyURLs[i],url)){
            if(i){memmove(historyURLs+1,historyURLs,i*sizeof(historyURLs[0]));wcsncpy_s(historyURLs[0],8192,url,_TRUNCATE);history_save();}
            return;
        }
    }
    if(historyCount<HISTORY_LIMIT)historyCount++;
    if(historyCount>1)memmove(historyURLs+1,historyURLs,(historyCount-1)*sizeof(historyURLs[0]));
    wcsncpy_s(historyURLs[0],8192,url,_TRUNCATE);
    history_save();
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
    if(!RectVisible(dc,&r))return;
    SetDCBrushColor(dc,color);
    FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
}

static void rounded(HDC dc, RECT r, COLORREF bg, COLORREF edge, int radius) {
    if(!RectVisible(dc,&r))return;
    HBRUSH b=(HBRUSH)GetStockObject(DC_BRUSH);
    HPEN p=(HPEN)GetStockObject(DC_PEN);
    SetDCBrushColor(dc,bg);
    SetDCPenColor(dc,edge);
    HGDIOBJ oldB = SelectObject(dc, b);
    HGDIOBJ oldP = SelectObject(dc, p);

    RoundRect(dc, r.left, r.top, r.right, r.bottom, S(radius), S(radius));

    SelectObject(dc, oldB);
    SelectObject(dc, oldP);

}

static void text(HDC dc, RECT r, const wchar_t *value,
    HFONT font, COLORREF color, UINT align) {

    if(!RectVisible(dc,&r))return;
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

#define ROW_STD S(68)
static RECT segment_rect(RECT row,int count,int bw,int i){
    int gap=S(4);
    int total=count*bw+(count-1)*gap;
    int x=row.right-S(18)-total;
    int y=row.top+(row.bottom-row.top-S(34))/2;
    return R(x+i*(bw+gap),y,bw,S(34));
}
static int settings_row(int x,int y,int w,int h,int action){
    RECT r=R(x,y,w,h);
    if(sRowCount<SETTINGS_ROWS)sRow[sRowCount++]=r;
    if(action)hit[action]=r;
    return y+h+S(10);
}
static int settings_head(int x,int y,int w){
    if(sHeadCount<SETTINGS_HEADS)sHead[sHeadCount++]=R(x,y,w,S(18));
    return y+S(26);
}
static void layout_settings(int w,int h){
    sRowCount=0;sHeadCount=0;
    int width=w-S(48);if(width>S(980))width=S(980);
    int x=(w-width)/2;
    int side=S(188);
    settingsContentLeft=x+side+S(20);
    int cx=settingsContentLeft;
    int cw=x+width-cx;
    int ny=S(172);
    for(int i=0;i<SEC_COUNT;i++){
        hit[sectionActions[i]]=R(x,ny,side,S(38));
        ny+=S(44);
    }
    int y=S(190);
    if(settingsSection==SEC_GENERAL){
        y=settings_head(cx,y,cw);
        y=settings_row(cx,y,cw,ROW_STD,0);
        {RECT rr=sRow[sRowCount-1];
         hit[A_SYSTEM]=segment_rect(rr,3,S(84),0);
         hit[A_LIGHT]=segment_rect(rr,3,S(84),1);
         hit[A_DARK]=segment_rect(rr,3,S(84),2);}
        y=settings_row(cx,y,cw,ROW_STD,A_SWV_SCROLL);
        y=settings_head(cx,y,cw);
        y=settings_row(cx,y,cw,ROW_STD,0);
        {RECT rr=sRow[sRowCount-1];
         hit[A_GOOGLE]=segment_rect(rr,2,S(104),0);
         hit[A_DDG]=segment_rect(rr,2,S(104),1);}
        y=settings_head(cx,y,cw);
        y=settings_row(cx,y,cw,ROW_STD,A_HISTORY);
        y=settings_row(cx,y,cw,ROW_STD,A_ACCOUNTS);
    } else if(settingsSection==SEC_PERFORMANCE){
        y=settings_head(cx,y,cw);
        y=settings_row(cx,y,cw,ROW_STD,A_ADAPTIVE);
        y=settings_row(cx,y,cw,ROW_STD,A_SWV_GAME);
        y=settings_row(cx,y,cw,S(100),0);
        y=settings_head(cx,y,cw);
        for(int i=0;i<(experimental?P_COUNT:P_LIMIT);i++)
            y=settings_row(cx,y,cw,ROW_STD,A_P0+i);
        y=settings_head(cx,y,cw);
        y=settings_row(cx,y,cw,ROW_STD,A_SWV_EXPERIMENTS);
    } else if(settingsSection==SEC_DOWNLOADS){
        y=settings_head(cx,y,cw);
        y=settings_row(cx,y,cw,ROW_STD,A_FOLDER);
        y=settings_row(cx,y,cw,ROW_STD,A_RESET);
        y=settings_row(cx,y,cw,ROW_STD,A_DOWNLOAD);
    } else if(settingsSection==SEC_DATA){
        y=settings_head(cx,y,cw);
        y=settings_row(cx,y,cw,ROW_STD,A_CLEAR_HISTORY);
        y=settings_row(cx,y,cw,ROW_STD,A_CLEAR_SITES);
        y=settings_row(cx,y,cw,ROW_STD,A_CLEAR_CACHE);
        y=settings_row(cx,y,cw,ROW_STD,A_CLEAR_DOWNLOADS);
        y=settings_row(cx,y,cw,ROW_STD,A_CLEAR_WINDOW);
        y=settings_head(cx,y,cw);
        y=settings_row(cx,y,cw,ROW_STD,A_ACCOUNTS);
    } else if(settingsSection==SEC_UPDATES){
        y=settings_head(cx,y,cw);
        y=settings_row(cx,y,cw,ROW_STD,A_UPDATE);
        y=settings_row(cx,y,cw,ROW_STD,0);
    } else {
        y=settings_head(cx,y,cw);
        y=settings_row(cx,y,cw,ROW_STD,0);
        y=settings_row(cx,y,cw,ROW_STD,0);
        y=settings_head(cx,y,cw);
        y=settings_row(cx,y,cw,ROW_STD,A_CACHE);
        y=settings_row(cx,y,cw,ROW_STD,A_DELETE);
    }
    sFoot=R(cx,y,cw,S(44));
    int bottom=sFoot.bottom;
    if(sRowCount)bottom=sRow[sRowCount-1].bottom;
    scrollMax=bottom+S(36)-h;
    if(scrollMax<0)scrollMax=0;
    if(scrollSettings>scrollMax)scrollSettings=scrollMax;
}

static void layout(void) {
    if (!window || IsIconic(window)) return;

    RECT r;
    GetClientRect(window, &r);
    int w = r.right;
    int h = r.bottom;

    if(layoutWidth==w&&layoutHeight==h&&layoutDpi==dpi&&layoutFull==(full?1:0)&&
       layoutSettings==(settings?1:0)&&layoutSection==settingsSection&&
       layoutHistory==(historyPage?1:0)&&layoutExperiments==(experimental?1:0)&&
       layoutTabCount==tabCount&&layoutActive==activeTab)
        return;

    layoutWidth=w;layoutHeight=h;layoutDpi=dpi;
    layoutFull=full?1:0;layoutSettings=settings?1:0;
    layoutSection=settingsSection;layoutHistory=historyPage?1:0;
    layoutExperiments=experimental?1:0;
    layoutTabCount=tabCount;layoutActive=activeTab;

    ZeroMemory(hit, sizeof(hit));
    if(full){
        ZeroMemory(tabRect,sizeof(tabRect)); ZeroMemory(tabCloseRect,sizeof(tabCloseRect));
        if(address)ShowWindow(address,SW_HIDE);
        if(findBox)ShowWindow(findBox,SW_HIDE);
        BOOL blank=tabs[activeTab].blank;
        if(newSearch){
            int width=w-S(80);if(width>S(580))width=S(580);
            newField=R((w-width)/2,h/3+S(55),width,S(49));
            MoveWindow(newSearch,newField.left+S(45),newField.top+S(13),width-S(60),S(26),TRUE);
            ShowWindow(newSearch,blank?SW_SHOW:SW_HIDE);
        }
        if(blank)quick_layout();
        view_resize(r);
        view_visible(!blank);
        return;
    }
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

    hit[A_MENU]=R(w-S(127),S(43),S(37),S(35));
    field = R(S(168), S(43), w-S(303), S(35));
    hit[A_INFO]=R(field.left,field.top,S(36),S(35));

    if (address) {
        MoveWindow(address,
            field.left+S(37), field.top+S(7),
            field.right-field.left-S(49), S(23), TRUE);

        ShowWindow(address, (settings||findOpen) ? SW_HIDE : SW_SHOW);
    }

    if (findBox) {
        int left=field.left+S(37);
        int width=field.right-left-S(126);
        if(width<S(80))width=S(80);
        MoveWindow(findBox,left,field.top+S(7),width,S(23),TRUE);
        ShowWindow(findBox,(findOpen&&!settings)?SW_SHOW:SW_HIDE);
    }

    if (settings) {
        if(historyPage) {
            int width = w-S(48);
            if (width > S(850)) width = S(850);
            int x = (w-width)/2;
            panel = R(x, S(103), width, S(400));
            if(historySearch) {
                MoveWindow(historySearch,panel.left+S(16),S(158),S(280),S(36),TRUE);
                ShowWindow(historySearch,SW_SHOW);
            }
            scrollMax=historyCount*S(58)+S(210)-h;
            if(scrollMax<0)scrollMax=0;
            if(scrollSettings>scrollMax)scrollSettings=scrollMax;
        } else {
            if(historySearch)ShowWindow(historySearch,SW_HIDE);
            layout_settings(w,h);
            panel=R(0,S(86),w,h-S(86));
        }
    }

    BOOL newPage=!settings && tabs[activeTab].blank;

    int searchWidth=w-S(80);
    if(searchWidth>S(580))searchWidth=S(580);

    int searchY=h/3+S(55);

    if(searchY<S(230))searchY=S(230);
    if(searchY>h-S(199))searchY=h-S(199);

    newField=R((w-searchWidth)/2,searchY,searchWidth,S(49));

    if(newSearch) {
        MoveWindow(newSearch,
            newField.left+S(45),
            newField.top+S(13),
            searchWidth-S(60),
            S(26),TRUE);

        ShowWindow(newSearch,newPage?SW_SHOW:SW_HIDE);
    }

    if(newPage)quick_layout();
    RECT content = {0, S(86), w, h};
    view_resize(content);
    view_visible(!settings && !newPage && !IsIconic(window));
}

static void icon_button(HDC dc, int action, int icon) {
    RECT r = hit[action];
    if(!RectVisible(dc,&r))return;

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

static BOOL history_matches(int i) {
    if(!historyQuery[0])return TRUE;
    return switch_contains(historyURLs[i],historyQuery);
}

static void paint_history(HDC dc) {
    int x=panel.left,w=panel.right-panel.left;
    text(dc,R(x,S(111),w-S(202),S(35)),L"History",headingFont,c.text,DT_LEFT);
    historyClearRect=R(x+w-S(142),S(111),S(142),S(36));
    rounded(dc,historyClearRect,hot==A_RESET?c.hover:c.card,c.border,10);
    text(dc,historyClearRect,L"Clear history",titleFont,c.muted,DT_CENTER);

    rounded(dc,R(panel.left+S(16),S(158),S(280),S(36)),c.field,c.border,18);

    RECT viewport;GetClientRect(window,&viewport);
    int contentHeight=viewport.bottom-S(86);
    scrollMax=historyCount>0?((historyCount*S(58)+S(158))-contentHeight):0;
    if(scrollMax<0)scrollMax=0;

    if(!historyCount){
        rounded(dc,R(x,S(158),w,S(88)),c.card,c.border,14);
        text(dc,R(x+S(16),S(176),w-S(32),S(40)),L"No browsing history yet",bodyFont,c.muted,DT_CENTER);
        return;
    }

    ZeroMemory(historyRowRect,sizeof(historyRowRect));
    int matched=0;
    for(int i=0;i<historyCount;i++){
        if(!history_matches(i))continue;
        int y=S(208)+matched*S(58)-scrollSettings;
        if(y+S(48)<S(86)||y>viewport.bottom)continue;
        RECT row=R(x,y,w,S(48));historyRowRect[i]=row;
        rounded(dc,row,c.card,c.border,12);
        text(dc,R(row.left+S(14),row.top+S(4),w-S(28),S(20)),L"Visited page",bodyFont,c.muted,DT_LEFT);
        text(dc,R(row.left+S(14),row.top+S(22),w-S(28),S(22)),historyURLs[i],titleFont,c.text,DT_LEFT);
        matched++;
    }
    if(!matched){
        rounded(dc,R(x,S(208),w,S(88)),c.card,c.border,14);
        text(dc,R(x+S(16),S(226),w-S(32),S(40)),L"No matching history",bodyFont,c.muted,DT_CENTER);
    }
}

static void paint_switch(HDC dc,int action,BOOL on){
    RECT row=hit[action];
    int w=S(44),h=S(24);
    RECT track=R(row.right-S(18)-w,row.top+(row.bottom-row.top-h)/2,w,h);
    rounded(dc,track,on?c.accent:c.field,on?c.accent:c.border,h/2);
    int k=h-S(6);
    RECT knob=R(on?track.right-S(3)-k:track.left+S(3),track.top+S(3),k,k);
    rounded(dc,knob,on?RGB(255,255,255):c.muted,on?RGB(255,255,255):c.muted,k/2>0?k/2:1);
}

static void paint_row_shell(HDC dc,RECT row,BOOL hovered){
    rounded(dc,row,hovered?c.hover:c.card,hovered?c.accent:c.border,14);
}

static void paint_row_text(HDC dc,RECT row,const wchar_t *title,
    const wchar_t *desc,int rightCut,COLORREF titleColor){
    int width=row.right-row.left-S(36)-rightCut;
    if(width<S(60))width=S(60);
    text(dc,R(row.left+S(18),row.top+S(10),width,S(22)),
        title,titleFont,titleColor,DT_LEFT);
    if(desc&&*desc)
        text(dc,R(row.left+S(18),row.top+S(33),width,S(20)),
            desc,bodyFont,c.muted,DT_LEFT);
}

static void paint_toggle_row(HDC dc,int action,const wchar_t *title,
    const wchar_t *desc,BOOL on){
    RECT row=hit[action];
    if(IsRectEmpty(&row)||!RectVisible(dc,&row))return;
    paint_row_shell(dc,row,hot==action);
    paint_row_text(dc,row,title,desc,S(74),c.text);
    paint_switch(dc,action,on);
}

static void paint_cycle_row(HDC dc,int action,const wchar_t *title,
    const wchar_t *desc,const wchar_t *value){
    RECT row=hit[action];
    if(IsRectEmpty(&row)||!RectVisible(dc,&row))return;
    paint_row_shell(dc,row,hot==action);
    paint_row_text(dc,row,title,desc,S(230),c.text);
    int w=S(200),h=S(34);
    RECT pill=R(row.right-S(18)-w,row.top+(row.bottom-row.top-h)/2,w,h);
    rounded(dc,pill,c.field,c.border,10);
    text(dc,R(pill.left+S(12),pill.top,pill.right-pill.left-S(38),h),
        value,titleFont,c.accent,DT_LEFT);
    svg_draw(dc,SVG_FORWARD,pill.right-S(27),pill.top+(h-S(14))/2,S(14),c.muted);
}

static void paint_action_row(HDC dc,int action,const wchar_t *title,
    const wchar_t *desc,const wchar_t *button,BOOL danger){
    RECT row=hit[action];
    if(IsRectEmpty(&row)||!RectVisible(dc,&row))return;
    COLORREF titleColor=danger?RGB(240,110,110):c.text;
    paint_row_shell(dc,row,hot==action);
    paint_row_text(dc,row,title,desc,S(154),titleColor);
    int w=S(124),h=S(34);
    RECT btn=R(row.right-S(18)-w,row.top+(row.bottom-row.top-h)/2,w,h);
    rounded(dc,btn,c.field,danger?RGB(120,52,52):c.border,10);
    text(dc,btn,button,titleFont,danger?RGB(240,110,110):c.accent,DT_CENTER);
}

static void paint_info_row(HDC dc,int index,const wchar_t *title,const wchar_t *desc){
    if(index<0||index>=sRowCount)return;
    RECT row=sRow[index];
    if(!RectVisible(dc,&row))return;
    paint_row_shell(dc,row,FALSE);
    paint_row_text(dc,row,title,desc,0,c.text);
}

static void paint_segment_row(HDC dc,int index,const wchar_t *title,
    const wchar_t *desc,const wchar_t *const options[],const int actions[],
    int count,int bw,int selected){
    if(index<0||index>=sRowCount)return;
    RECT row=sRow[index];
    if(!RectVisible(dc,&row))return;
    paint_row_shell(dc,row,FALSE);
    int total=count*bw+(count-1)*S(4);
    paint_row_text(dc,row,title,desc,total+S(12),c.text);
    for(int i=0;i<count;i++){
        RECT seg=segment_rect(row,count,bw,i);
        BOOL on=i==selected;
        rounded(dc,seg,on?c.selected:(hot==actions[i]?c.hover:c.field),
            on?c.accent:c.border,10);
        text(dc,seg,options[i],titleFont,on?c.accent:c.text,DT_CENTER);
    }
}

static void paint_perf_info(HDC dc,int index){
    if(index<0||index>=sRowCount)return;
    RECT row=sRow[index];
    if(!RectVisible(dc,&row))return;
    paint_row_shell(dc,row,FALSE);
    int left=row.left+S(18);
    int width=row.right-row.left-S(36);
    text(dc,R(left,row.top+S(10),width,S(22)),swv_perf_status(),
        titleFont,c.accent,DT_LEFT);
    text(dc,R(left,row.top+S(36),width,S(22)),swv_perf_stats(),
        bodyFont,c.text,DT_LEFT);
    text(dc,R(left,row.top+S(62),width,S(22)),
        L"Automatic low RAM, battery saving and Minecraft detection.",
        bodyFont,c.muted,DT_LEFT);
}

static void paint_settings_sidebar(HDC dc){
    RECT cr;GetClientRect(window,&cr);
    int width=cr.right-S(48);if(width>S(980))width=S(980);
    int x=(cr.right-width)/2;
    int side=S(188);
    text(dc,R(x,S(100),side,S(36)),L"Settings",headingFont,c.text,DT_LEFT);
    text(dc,R(x,S(138),side,S(20)),L"Search WV",bodyFont,c.muted,DT_LEFT);
    for(int i=0;i<SEC_COUNT;i++){
        RECT item=hit[sectionActions[i]];
        if(IsRectEmpty(&item))continue;
        BOOL selected=!historyPage&&settingsSection==i;
        BOOL hovered=hot==sectionActions[i];
        if(selected||hovered)
            rounded(dc,item,selected?c.selected:c.hover,
                selected?c.border:c.hover,11);
        svg_draw(dc,sectionIcons[i],item.left+S(12),
            item.top+(item.bottom-item.top-S(18))/2,S(18),
            selected?c.accent:(hovered?c.text:c.muted));
        RECT label=item;
        label.left+=S(40);
        label.right-=S(10);
        text(dc,label,sectionNames[i],titleFont,
            selected?c.accent:c.text,DT_LEFT);
    }
}

static void paint_settings(HDC dc){
    RECT cr;GetClientRect(window,&cr);
    int width=cr.right-S(48);if(width>S(980))width=S(980);
    int x=(cr.right-width)/2;
    int cx=settingsContentLeft;
    int cw=x+width-cx;

    static const wchar_t *sectionDesc[SEC_COUNT]={
        L"Appearance, search and everyday browsing.",
        L"Choose how Search WV starts and handles inactive tabs.",
        L"Control where downloaded files are saved.",
        L"Clear saved data whenever you choose. Nothing is removed automatically on exit.",
        L"Check for a newer version of Search WV.",
        L"Version, maintenance and removal."
    };

    text(dc,R(cx,S(102),cw,S(38)),sectionNames[settingsSection],
        headingFont,c.text,DT_LEFT);
    text(dc,R(cx,S(143),cw,S(22)),sectionDesc[settingsSection],
        bodyFont,c.muted,DT_LEFT);

    int hi=0;
    if(settingsSection==SEC_GENERAL){
        static const wchar_t *heads[]={L"APPEARANCE",L"SEARCH",L"BROWSING"};
        static const wchar_t *themeOptions[]={L"System",L"Light",L"Dark"};
        static const int themeActions[]={A_SYSTEM,A_LIGHT,A_DARK};
        static const wchar_t *engineOptions[]={L"Google",L"DuckDuckGo"};
        static const int engineActions[]={A_GOOGLE,A_DDG};
        for(int i=0;i<3;i++,hi++)
            if(hi<sHeadCount)text(dc,sHead[hi],heads[i],bodyFont,c.muted,DT_LEFT);
        paint_segment_row(dc,0,L"Theme",L"Choose how Search WV looks.",
            themeOptions,themeActions,3,S(84),theme);
        paint_toggle_row(dc,A_SWV_SCROLL,L"Smooth scrolling",
            L"Animate scrolling and page movements.",(swvMode&4)!=0);
        paint_segment_row(dc,2,L"Default search engine",
            L"Used when you type a search instead of a URL.",
            engineOptions,engineActions,2,S(104),provider);
        paint_action_row(dc,A_HISTORY,L"Browsing history",
            L"Open the history page with search.",L"Open",FALSE);
        paint_action_row(dc,A_ACCOUNTS,L"Passwords & accounts",
            L"Manage saved passwords and saved website data.",L"Manage",FALSE);
    } else if(settingsSection==SEC_PERFORMANCE){
        static const wchar_t *heads[]={L"MODES",L"TABS & MEMORY",L"ADVANCED"};
        for(int i=0;i<3;i++,hi++)
            if(hi<sHeadCount)text(dc,sHead[hi],heads[i],bodyFont,c.muted,DT_LEFT);
        paint_toggle_row(dc,A_ADAPTIVE,L"Adaptive performance",
            L"Automatically lower activity for low RAM, battery saver and Minecraft.",
            swv_perf_enabled());
        paint_toggle_row(dc,A_SWV_GAME,L"Minecraft mode",
            L"Low-memory profile with a 5 second policy pass and reduced background activity.",
            (swvMode&2)!=0);
        paint_perf_info(dc,2);
        int count=experimental?P_COUNT:P_LIMIT;
        for(int i=0;i<count;i++)
            paint_cycle_row(dc,A_P0+i,labels[i],tuneDesc[i],values[i][tuning[i]]);
        paint_toggle_row(dc,A_SWV_EXPERIMENTS,L"Experimental WebView2 options",
            L"Show renderer limit and feature switches. Restart to apply.",
            (swvMode&1)!=0);
    } else if(settingsSection==SEC_DOWNLOADS){
        if(hi<sHeadCount)text(dc,sHead[hi++],L"SAVE LOCATION",bodyFont,c.muted,DT_LEFT);
        paint_action_row(dc,A_FOLDER,L"Download folder",
            folder[0]?folder:L"Windows Downloads folder",L"Choose folder",FALSE);
        paint_action_row(dc,A_RESET,L"Use default folder",
            L"Save files in your Windows Downloads folder.",L"Use default",FALSE);
        paint_action_row(dc,A_DOWNLOAD,L"Open Downloads",
            L"View active and completed downloads, or clear them.",L"Open",FALSE);
    } else if(settingsSection==SEC_DATA){
        static const wchar_t *heads[]={L"BROWSING DATA",L"ACCOUNTS"};
        for(int i=0;i<2;i++,hi++)
            if(hi<sHeadCount)text(dc,sHead[hi],heads[i],bodyFont,c.muted,DT_LEFT);
        paint_action_row(dc,A_CLEAR_HISTORY,L"Browsing history",
            L"Search WV history and WebView2 browsing history.",L"Clear",FALSE);
        paint_action_row(dc,A_CLEAR_SITES,L"Cookies and site data",
            L"Signs you out of websites and removes local site storage.",L"Clear",FALSE);
        paint_action_row(dc,A_CLEAR_CACHE,L"Cache",
            L"Cached page files. Sites reload assets on the next visit.",L"Clear",FALSE);
        paint_action_row(dc,A_CLEAR_DOWNLOADS,L"Download history",
            L"Removes the Downloads list. Files on disk are kept.",L"Clear",FALSE);
        paint_action_row(dc,A_CLEAR_WINDOW,L"Window history",
            L"Recently closed tabs and this window's history list.",L"Clear",FALSE);
        paint_action_row(dc,A_ACCOUNTS,L"Passwords & accounts",
            L"Saved vault entries, WebView2 passwords and site data.",L"Manage",FALSE);
    } else if(settingsSection==SEC_UPDATES){
        if(hi<sHeadCount)text(dc,sHead[hi++],L"UPDATES",bodyFont,c.muted,DT_LEFT);
        paint_action_row(dc,A_UPDATE,L"Check for updates",
            L"Use the installed Search WV Updater to look for a newer version.",
            L"Check now",FALSE);
        paint_info_row(dc,1,L"Current version",SWV_VERSION);
    } else {
        static const wchar_t *heads[]={L"SEARCH WV",L"MAINTENANCE"};
        for(int i=0;i<2;i++,hi++)
            if(hi<sHeadCount)text(dc,sHead[hi],heads[i],bodyFont,c.muted,DT_LEFT);
        paint_info_row(dc,0,L"Version",SWV_VERSION);
        paint_info_row(dc,1,L"Engine",L"Microsoft Edge WebView2 (Evergreen Runtime)");
        paint_action_row(dc,A_CACHE,L"Clear dependency cache",
            L"Removes cached WebView2 SDK and aria2 download files.",L"Clear",FALSE);
        paint_action_row(dc,A_DELETE,L"Delete Search WV",
            L"Launch the uninstaller for this installation.",L"Uninstall",TRUE);
    }

    const wchar_t *foot=L"";
    BOOL accent=FALSE;
    if(settingsSection==SEC_GENERAL)foot=L"Changes are saved as soon as you make them.";
    else if(settingsSection==SEC_PERFORMANCE)foot=L"Restart Search WV to apply WebView2 performance changes.";
    else if(settingsSection==SEC_DOWNLOADS){
        foot=folder[0]?L"Custom folders are remembered for this Windows user.":
            L"Files are saved in your Windows Downloads folder by default.";
    } else if(settingsSection==SEC_DATA){
        foot=settingsNotice[0]?settingsNotice:
            L"Nothing is cleared automatically when Search WV closes.";
        accent=settingsNotice[0]!=0;
    } else if(settingsSection==SEC_UPDATES)foot=L"The updater is available in installed builds.";
    else foot=L"An original native Win32 browser shell powered by the installed WebView2 Runtime.";
    if(foot[0]&&RectVisible(dc,&sFoot))
        text(dc,sFoot,foot,bodyFont,accent?c.accent:c.muted,DT_LEFT);
}

static void paint_tabs(HDC dc) {
    for(int i=0;i<tabCount;++i) {
        RECT r=tabRect[i];

        if(IsRectEmpty(&r)||!RectVisible(dc,&r))continue;

        BOOL selected=i==activeTab;
        BOOL hovered=hot==TAB_PICK+i || hot==TAB_CLOSE+i;

        if(selected||hovered)
            rounded(dc,r,selected?c.field:c.hover,
                selected?c.border:c.hover,9);

        RECT label=r;
        label.left+=S(10);
        if(tabs[i].icon){
            DrawIconEx(dc,label.left,r.top+S(6),tabs[i].icon,S(16),S(16),0,NULL,DI_NORMAL);
            label.left+=S(20);
        }
        if(tabs[i].pinned){
            text(dc,R(label.left,r.top,S(14),S(28)),L"\x2605",bodyFont,c.accent,DT_CENTER);
            label.left+=S(16);
        }
        if(tabs[i].muted){
            text(dc,R(label.left,r.top,S(18),S(28)),L"M",bodyFont,c.accent,DT_CENTER);
            label.left+=S(18);
        }
        if(tabs[i].busy)fill(dc,R(r.left+S(5),r.bottom-S(3),r.right-r.left-S(10),S(2)),c.accent);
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

    for(int i=0;i<6;i++){
        RECT tile=hit[A_LINK0+i];
        if(IsRectEmpty(&tile))continue;
        rounded(dc,tile,hot==A_LINK0+i?c.hover:c.card,c.border,10);
        InflateRect(&tile,-S(9),0);text(dc,tile,view_quick(i,TRUE),bodyFont,c.text,DT_CENTER);
    }
    int middle=r.right/2;
    int y=newField.top;

    if(!svg_logo(dc,middle-S(32),y-S(132),S(64))&&appIcon)
        DrawIconEx(dc,middle-S(32),y-S(132),appIcon,
            S(64),S(64),0,NULL,DI_NORMAL);

    text(dc,R(0,y-S(62),r.right,S(48)),
        privateWindow?L"Private window":L"Search WV",headingFont,c.text,DT_CENTER);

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
    if(full){if(tabs[activeTab].blank)paint_new_tab(dc);return;}
    fill(dc,R(0,0,r.right,S(36)),c.title);
    fill(dc,R(0,S(36),r.right,S(50)),c.toolbar);

    fill(dc,R(0,S(35),r.right,1),c.border);
    fill(dc,R(0,S(85),r.right,1),c.border);

    if (!svg_logo(dc,S(12),S(7),S(22)) && appIcon)
        DrawIconEx(dc,S(12),S(7),appIcon,S(22),S(22),0,NULL,DI_NORMAL);

    text(dc,R(S(43),0,S(105),S(36)),
        privateWindow?L"Private":L"Search WV",titleFont,c.text,DT_LEFT);

    paint_tabs(dc);

    icon_button(dc,A_MINIMIZE,SVG_MINIMIZE);
    icon_button(dc,A_MAXIMIZE,IsZoomed(hwnd)?SVG_RESTORE:SVG_MAXIMIZE);
    icon_button(dc,A_CLOSE,SVG_CLOSE);

        icon_button(dc,A_BACK,SVG_BACK);
        icon_button(dc,A_FORWARD,SVG_FORWARD);
    icon_button(dc,A_RELOAD,tabs[activeTab].busy?SVG_CLOSE:SVG_RELOAD);
    if(hot==A_MENU)rounded(dc,hit[A_MENU],c.hover,c.hover,8);
    text(dc,hit[A_MENU],L"\x22EF",titleFont,c.text,DT_CENTER);
    icon_button(dc,A_HOME,SVG_HOME);
    icon_button(dc,A_DOWNLOAD,SVG_DOWNLOAD);
    icon_button(dc,A_SETTINGS,SVG_SETTINGS);

    rounded(dc,field,c.field,c.border,18);
    if(findOpen&&!settings) {
        svg_draw(dc,SVG_SEARCH,field.left+S(11),field.top+S(8),S(18),c.accent);
        if(findHasQuery) {
            wchar_t statusText[64]=L"";
            if(findMatches>0)
                swprintf_s(statusText,64,L"%d / %d",
                    findActive>=0?findActive+1:1,findMatches);
            else
                wcscpy_s(statusText,64,L"No results");
            text(dc,R(field.right-S(122),field.top,S(104),S(35)),
                statusText,bodyFont,findMatches>0?c.muted:c.accent,DT_RIGHT);
        }
    }
    else if(!settings&&!tabs[activeTab].blank)text(dc,hit[A_INFO],L"\x24D8",bodyFont,c.accent,DT_CENTER);
    else svg_draw(dc,SVG_SEARCH,field.left+S(11),field.top+S(8),S(18),c.muted);

    RECT viewport={0,S(86),r.right,r.bottom};
    BOOL paintContent=RectVisible(dc,&viewport);
    if (settings) {
        RECT label = field;
        label.left += S(37);
        text(dc,label,L"Settings",bodyFont,c.muted,DT_LEFT);
        if(paintContent){
            if(historyPage){
                int saved=SaveDC(dc);
                IntersectClipRect(dc,0,S(86),r.right,r.bottom);
                SetViewportOrgEx(dc,0,-scrollSettings,NULL);
                paint_history(dc);
                RestoreDC(dc,saved);
            } else {
                paint_settings_sidebar(dc);
                int saved=SaveDC(dc);
                IntersectClipRect(dc,settingsContentLeft-S(6),S(86),r.right-S(12),r.bottom);
                SetViewportOrgEx(dc,0,-scrollSettings,NULL);
                paint_settings(dc);
                RestoreDC(dc,saved);
            }
            if(scrollMax){
                int height=r.bottom-S(86),thumb=MulDiv(height,height,height+scrollMax);
                int left=r.right-S(8);
                if(!historyPage){
                    int sw=r.right-S(48);if(sw>S(980))sw=S(980);
                    int sx=(r.right-sw)/2;
                    left=sx+sw+S(6);
                }
                fill(dc,R(left,S(86)+MulDiv(scrollSettings,height-thumb,scrollMax),S(4),thumb),c.accent);
            }
        }
    } else if(paintContent&&tabs[activeTab].blank) {
        paint_new_tab(dc);
    }
}

static void open_page(const wchar_t *url) {
    BOOL blank=!wcscmp(url,L"about:blank");
    if(blank) {
        SetWindowTextW(address,L"");
        if(newSearch)SetWindowTextW(newSearch,L"");
        browser_tab_title(tabs[activeTab].id,L"New tab");
    }
    if(tabs[activeTab].blank!=blank) {
        tabs[activeTab].blank=blank;
        layout();
        InvalidateRect(window,NULL,FALSE);
    }
    view_navigate(url);
    if(blank)SetFocus(newSearch?newSearch:address);
}

static void navigate(void) {
    wchar_t input[8192];
    GetWindowTextW(address,input,8192);

    wchar_t *q = input;
    while (*q == L' ' || *q == L'\t') ++q;

    size_t length=wcslen(q);
    while(length&&(q[length-1]==L' '||q[length-1]==L'\t'))q[--length]=0;
    if (!*q) return;

    if (!_wcsnicmp(q,L"https://",8) ||
        !_wcsnicmp(q,L"http://",7) ||
        !wcscmp(q,L"about:blank")) {

        open_page(q);
        view_focus();
        return;
    }

    if (!wcschr(q,L' ') && !wcschr(q,L'\t')) {
        size_t n=wcscspn(q,L"/?#");
        const wchar_t *colon=wmemchr(q,L':',n);
        size_t host=colon?(size_t)(colon-q):n;
        BOOL local=(host==9&&!_wcsnicmp(q,L"localhost",9))||
                   (host==9&&!_wcsnicmp(q,L"127.0.0.1",9));
        BOOL port=!colon;
        if(colon&&colon+1<q+n&&q+n-colon<=6){
            unsigned value=0;port=TRUE;
            for(const wchar_t *v=colon+1;v<q+n;v++){
                if(*v<L'0'||*v>L'9'){port=FALSE;break;}
                value=10*value+(unsigned)(*v-L'0');
            }
            if(!value||value>65535)port=FALSE;
        }
        if(port&&host&&!wmemchr(q,L'@',n)&&(local||wmemchr(q,L'.',host))){
            wchar_t url[8200];
            swprintf_s(url,8200,local?L"http://%ls":L"https://%ls",q);
            open_page(url);view_focus();return;
        }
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

static void toggle_history(BOOL on) {
    if(on&&findOpen)find_close();
    if(full)toggle_full();
    settings=on;
    historyPage=on;
    scrollSettings=0;
    settingsNotice[0]=0;
    hot=A_NONE;
    layout();
    if(on)SetFocus(window);else view_focus();
    InvalidateRect(window,NULL,FALSE);
}

static void toggle_settings(BOOL on) {
    scrollSettings=0;
    historyPage=FALSE;
    if(on&&findOpen) {
        findOpen=FALSE;
        findHasQuery=FALSE;
        findMatches=0;
        view_find(L"",FALSE,TRUE);
        if(findBox)ShowWindow(findBox,SW_HIDE);
    }
    settings = on;
    settingsNotice[0]=0;
    hot = A_NONE;
    layout();

    if (!on) view_focus();
    else SetFocus(window);

    InvalidateRect(window,NULL,FALSE);
}

static void toggle_full(void) {
    if(!full){
        if(settings)toggle_settings(FALSE);
        MONITORINFO m={sizeof(m)};
        if(!GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&m))return;
        ZeroMemory(&placement,sizeof(placement));
        placement.length=sizeof(placement);
        if(!GetWindowPlacement(window,&placement))return;
        oldStyle=GetWindowLongPtrW(window,GWL_STYLE);
        if(IsZoomed(window)||IsIconic(window))ShowWindow(window,SW_RESTORE);
        full=TRUE;
        SetWindowLongPtrW(window,GWL_STYLE,
            (oldStyle&~(WS_THICKFRAME|WS_CAPTION|WS_SYSMENU|WS_MAXIMIZE|WS_MINIMIZE|
                        WS_MAXIMIZEBOX|WS_MINIMIZEBOX))|WS_POPUP|WS_VISIBLE);
        RECT r=m.rcMonitor;
        SetWindowPos(window,HWND_TOPMOST,r.left,r.top,
            r.right-r.left,r.bottom-r.top,
            SWP_FRAMECHANGED|SWP_SHOWWINDOW);
        SetForegroundWindow(window);
    }else{
        full=FALSE;
        SetWindowLongPtrW(window,GWL_STYLE,oldStyle);
        SetWindowPos(window,HWND_NOTOPMOST,0,0,0,0,
            SWP_FRAMECHANGED|SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        SetWindowPlacement(window,&placement);
        SetWindowPos(window,HWND_NOTOPMOST,0,0,0,0,
            SWP_FRAMECHANGED|SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    }
    layout();InvalidateRect(window,NULL,FALSE);
    if(tabs[activeTab].blank&&newSearch)SetFocus(newSearch);else view_focus();
}
static int index_for(int id){
    for(int i=0;i<tabCount;++i)if(tabs[i].id==id)return i;
    return -1;
}
void browser_indicator(int id,BOOL busy){
    int i=index_for(id);if(i<0)return;
    tabs[i].busy=busy;InvalidateRect(window,&tabRect[i],FALSE);
    if(i==activeTab)InvalidateRect(window,&hit[A_RELOAD],FALSE);
}
void browser_icon(int id,HICON icon){
    int i=index_for(id);
    if(i<0){if(icon)DestroyIcon(icon);return;}
    if(tabs[i].icon)DestroyIcon(tabs[i].icon);
    tabs[i].icon=icon;InvalidateRect(window,&tabRect[i],FALSE);
}
void browser_muted(int id,BOOL muted){
    int i=index_for(id);if(i<0)return;
    tabs[i].muted=muted;InvalidateRect(window,&tabRect[i],FALSE);
}
static void tab_select(int index) {
    if(full)toggle_full();
    if(index<0||index>=tabCount)return;

    if(findOpen) {
        findOpen=FALSE;
        findHasQuery=FALSE;
        findMatches=0;
        findActive=-1;
        view_find(L"",FALSE,TRUE);
        if(findBox)ShowWindow(findBox,SW_HIDE);
    }
    activeTab=index;

    settings=FALSE;
    hot=A_NONE;
    if(newSearch)SetWindowTextW(newSearch,L"");
    SetFocus(window);
    SetWindowTextW(address,L"");

    view_select_tab(tabs[index].id);
    layout();
    if(tabs[index].blank)SetFocus(newSearch?newSearch:address);
    else view_focus();
    InvalidateRect(window,NULL,FALSE);
}

static int tab_add_model(void) {
    if(tabCount>=MAX_TABS){PostMessageW(window,SWV_NOTICE,1,0);return 0;}

    int index=tabCount++;
    ZeroMemory(&tabs[index],sizeof(TabModel));
    tabs[index].id=nextTabId++;
    tabs[index].blank=TRUE;
    wcscpy_s(tabs[index].title,128,L"New tab");

    tab_select(index);

    return tabs[index].id;
}

static void tab_remove(int index) {
    if(index<0||index>=tabCount)return;

    if(tabs[index].pinned&&swvp_dialog(window,L"Close pinned tab?",L"Search WV",MB_YESNO|MB_DEFBUTTON2)!=IDYES)return;
    if(tabCount==1) {
        SendMessageW(window,WM_CLOSE,0,0);
        return;
    }

    BOOL selected=index==activeTab;
    int removed=tabs[index].id;
    view_keep_closed(removed);
    browser_icon(removed,NULL);

    for(int i=index;i<tabCount-1;++i)
        tabs[i]=tabs[i+1];

    tabCount--;

    if(index<activeTab)activeTab--;
    if(activeTab>=tabCount)activeTab=tabCount-1;

    if(selected)tab_select(activeTab);
    else {
        RECT r;
        GetClientRect(window,&r);
        layout_tabs(r.right);
        r.bottom=S(36);
        InvalidateRect(window,&r,FALSE);
    }
    view_close_tab(removed);
}

void browser_tab_source(int id,const wchar_t *url) {
    if(!url)return;
    if(url[0]&&wcscmp(url,L"about:blank")&&privateWindow==FALSE)
        history_record(url);

    for(int i=0;i<tabCount;++i) {
        if(tabs[i].id!=id)continue;

        BOOL blank=!wcscmp(url,L"about:blank")||!url[0];
        BOOL changed=tabs[i].blank!=blank;

        tabs[i].blank=blank;

        if(i==activeTab) {
            if(full&&blank)toggle_full();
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
            if(!wcscmp(tabs[i].title,title[0]?title:L"New tab"))return;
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

void browser_open(const wchar_t *url){
    int id=tab_add_model();
    if(!id)return;
    view_new_tab(id,L"about:blank");open_page(url);view_focus();
}
static void settings_data_done(int kind,BOOL ok){
    if(!ok){
        wcscpy_s(settingsNotice,128,kind==SWV_CLEAR_HISTORY?L"Could not clear browsing history.":
            kind==SWV_CLEAR_SITES?L"Could not clear cookies and site data.":
            kind==SWV_CLEAR_CACHE?L"Could not clear the cache.":
            kind==SWV_CLEAR_DOWNLOAD_HISTORY?L"Could not clear download history.":
            L"Could not clear data.");
    } else {
        wcscpy_s(settingsNotice,128,kind==SWV_CLEAR_HISTORY?L"Browsing history cleared.":
            kind==SWV_CLEAR_SITES?L"Cookies and site data cleared.":
            kind==SWV_CLEAR_CACHE?L"Cache cleared.":
            kind==SWV_CLEAR_DOWNLOAD_HISTORY?L"Download history cleared.":
            kind==SWV_CLEAR_PASSWORDS?L"Saved passwords cleared.":
            L"Selected data cleared.");
    }
    if(window)InvalidateRect(window,NULL,FALSE);
}
static void settings_section(int section){
    if(section<0||section>=SEC_COUNT)return;
    settingsSection=section;
    scrollSettings=0;
    settingsNotice[0]=0;
    hot=A_NONE;
    layout();
    if(perf_page())swv_perf_poll(TRUE);
    InvalidateRect(window,NULL,FALSE);
}
static void action(int a) {
    if(a>=A_LINK0&&a<=A_LINK5){
        wchar_t target[8192];
        wcscpy_s(target,8192,view_quick(a-A_LINK0,FALSE));
        if(*target){open_page(target);view_focus();}
        return;
    }
    if(full&&(a==A_SETTINGS||a==A_HOME||a==A_FOCUS||a==A_FIND))toggle_full();
    if(a==A_FULL){toggle_full();return;}
    if(a==A_FIND){find_show();return;}
    if(a==A_READER){view_reader_toggle();return;}
    if(a==A_TAB_SWITCHER){tab_switcher_show();return;}
    if(a==A_ZOOM_IN){view_zoom(1);return;}
    if(a==A_ZOOM_OUT){view_zoom(-1);return;}
    if(a==A_ZOOM_RESET){view_zoom(0);return;}
    if(a==A_HISTORY){toggle_history(!historyPage||!settings);return;}
    if(a==A_STOP){
        if(findOpen)find_close();
        else if(full)toggle_full();
        else if(tabs[activeTab].busy)view_stop();
        return;
    }
    if(a>=A_MENU&&a<=A_BOOKS){
        if(a==A_INFO&&(settings||tabs[activeTab].blank)){SetFocus(address);return;}
        POINT pt={hit[a==A_INFO?A_INFO:A_MENU].left,S(80)};
        ClientToScreen(window,&pt);view_menu(a,pt);return;
    }

    if(settings && !historyPage && a>=A_NAV_GENERAL && a<=A_NAV_ABOUT) {
        settings_section(a-A_NAV_GENERAL);
        return;
    }
    if(perf_page() && a==A_ADAPTIVE) {
        swv_perf_toggle();
        hot=A_NONE;
        InvalidateRect(window,NULL,FALSE);
        return;
    }
    if(settings &&
       a>=A_SWV_EXPERIMENTS &&
       a<=A_SWV_SCROLL) {

        swvMode ^= 1u << (a-A_SWV_EXPERIMENTS);

        experimental=(swvMode&1)!=0;
        swv_save_modes();

        hot=A_NONE;
        layout();
        InvalidateRect(window,NULL,FALSE);
        return;
    }
    if(perf_page() && a>=A_P0 && a<A_P0+(experimental?P_COUNT:P_LIMIT)) {
        int i=a-A_P0;
        tuning[i]=(tuning[i]+1)%choices[i];
        save_preferences();
        InvalidateRect(window,NULL,FALSE);
        return;
    }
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
        if(privateWindow){PostMessageW(window,SWV_NOTICE,2,0);break;}
        accounts_open(window,is_dark());
        break;

    case A_CACHE:
        if(swvp_dialog(window,L"Remove cached WebView2 SDK and aria2 downloads?",L"Search WV",MB_YESNO|MB_ICONQUESTION)==IDYES){
            swv_clear_dependency_cache();
            wcscpy_s(settingsNotice,128,L"Dependency cache cleared.");
            InvalidateRect(window,NULL,FALSE);
        }
        break;

    case A_CLEAR_HISTORY:
        if(swvp_dialog(window,L"Clear Search WV and WebView2 browsing history?",L"Search WV",MB_YESNO|MB_DEFBUTTON2)==IDYES){
            historyCount=0;
            history_save();
            wcscpy_s(settingsNotice,128,L"Clearing browsing history...");
            InvalidateRect(window,NULL,FALSE);
            view_clear_saved_data(SWV_CLEAR_HISTORY,NULL,NULL);
        }
        break;

    case A_CLEAR_SITES:
        if(swvp_dialog(window,L"Clear all website cookies and site data? This may sign you out of every website.",L"Search WV",MB_YESNO|MB_DEFBUTTON2)==IDYES){
            wcscpy_s(settingsNotice,128,L"Clearing cookies and site data...");
            InvalidateRect(window,NULL,FALSE);
            view_clear_saved_data(SWV_CLEAR_SITES,NULL,NULL);
        }
        break;

    case A_CLEAR_CACHE:
        if(swvp_dialog(window,L"Clear the WebView2 disk cache? Open pages will reload their assets.",L"Search WV",MB_YESNO)==IDYES){
            wcscpy_s(settingsNotice,128,L"Clearing cache...");
            InvalidateRect(window,NULL,FALSE);
            view_clear_saved_data(SWV_CLEAR_CACHE,NULL,NULL);
        }
        break;

    case A_CLEAR_DOWNLOADS:
        if(swvp_dialog(window,L"Clear the download history? Files on disk are kept.",L"Search WV",MB_YESNO|MB_DEFBUTTON2)==IDYES){
            swvd_clear_history();
            wcscpy_s(settingsNotice,128,L"Clearing download history...");
            InvalidateRect(window,NULL,FALSE);
            view_clear_saved_data(SWV_CLEAR_DOWNLOAD_HISTORY,NULL,NULL);
        }
        break;

    case A_CLEAR_WINDOW:
        view_clear_window_history();
        wcscpy_s(settingsNotice,128,L"Window history cleared.");
        InvalidateRect(window,NULL,FALSE);
        break;

    case A_DELETE: {
        wchar_t module[MAX_PATH]={0},*slash=NULL;
        GetModuleFileNameW(NULL,module,MAX_PATH);slash=wcsrchr(module,L'\\');if(slash)*slash=0;
        wchar_t deleter[MAX_PATH];swprintf_s(deleter,MAX_PATH,L"%ls\\Search WV Deletion.exe",module);
        if(GetFileAttributesW(deleter)==INVALID_FILE_ATTRIBUTES)
            swvp_dialog(window,L"The deletion executable is available in installed builds.",L"Search WV",MB_OK|MB_ICONINFORMATION);
        else ShellExecuteW(window,L"open",deleter,L"/uninstall",module,SW_SHOWNORMAL);
        break;
    }

    case A_UPDATE: {
        wchar_t module[MAX_PATH]={0}, *slash=NULL;
        GetModuleFileNameW(NULL,module,MAX_PATH);
        slash=wcsrchr(module,L'\\'); if(slash)*slash=0;
        wchar_t updater[MAX_PATH]; swprintf_s(updater,MAX_PATH,L"%ls\\Search WV Updater.exe",module);
        DWORD updaterAttrs=GetFileAttributesW(updater);
        if(updaterAttrs==INVALID_FILE_ATTRIBUTES||(updaterAttrs&FILE_ATTRIBUTE_DIRECTORY)){
            swvp_dialog(window,L"The updater is available in installed builds. Export or rebuild with the installer targets.",L"Search WV",MB_OK|MB_ICONINFORMATION);
            break;
        }
        wchar_t manifest[2048]={0};
        HKEY key=NULL;
        if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\Search WV",0,KEY_READ,&key)==ERROR_SUCCESS){
            DWORD n=sizeof(manifest);RegQueryValueExW(key,L"UpdateManifestUrl",NULL,NULL,(BYTE*)manifest,&n);RegCloseKey(key);
        }
        wchar_t args[4096];
        swprintf_s(args,4096,L"--check --wait-pid %lu --manifest \"%ls\"",(unsigned long)GetCurrentProcessId(),manifest);
        ShellExecuteW(window,L"open",updater,args,module,SW_SHOWNORMAL);
        break;
    }

    case A_BACK:
        if(settings){toggle_settings(FALSE);break;}
        view_back();
        break;
    case A_FORWARD:
        if(settings) toggle_settings(FALSE);
        view_forward();
        break;
    case A_RELOAD:
        if(settings) toggle_settings(FALSE);
        if(tabs[activeTab].busy)view_stop();else view_reload();
        break;
    case A_HOME:
        if(settings)toggle_settings(FALSE);
        if(findOpen)find_close();
        open_page(L"about:blank");
        break;
    case A_DOWNLOAD:
        /* SWVD_TOOLBAR_V1 */
        swvd_show(window);
        break;
    case A_HISTORY:
        toggle_history(!historyPage||!settings);
        break;
    case A_SETTINGS:
        toggle_settings(!settings);
        break;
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

    case A_FIND:
        find_show();
        break;

    case A_ZOOM_IN:
        view_zoom(1);
        break;

    case A_ZOOM_OUT:
        view_zoom(-1);
        break;

    case A_ZOOM_RESET:
        view_zoom(0);
        break;
    }
}

static void invalidate_hit(HWND hwnd,int value) {
    if(settings&&scrollSettings){InvalidateRect(hwnd,NULL,FALSE);return;}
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
    if(settings&&p.y>=S(86)&&(historyPage||p.x>=settingsContentLeft))
        p.y+=scrollSettings;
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

    if(msg==WM_KEYDOWN && wp=='A' && (GetKeyState(VK_CONTROL)&0x8000)) {
        SendMessageW(hwnd,EM_SETSEL,0,-1);
        return 0;
    }

    return DefSubclassProc(hwnd,msg,wp,lp);
}

static void find_apply(BOOL restart,BOOL backwards) {
    wchar_t text[512]={0};
    if(findBox)GetWindowTextW(findBox,text,512);
    findHasQuery=text[0]!=0;
    if(!findHasQuery) {
        findMatches=0;
        findActive=-1;
    }
    view_find(findHasQuery?text:L"",backwards,restart);
    InvalidateRect(window,&field,FALSE);
}

static void find_show(void) {
    if(tabs[activeTab].blank)return;
    if(settings)toggle_settings(FALSE);
    findOpen=TRUE;
    layout();
    if(findBox) {
        ShowWindow(findBox,SW_SHOW);
        SetFocus(findBox);
        SendMessageW(findBox,EM_SETSEL,0,-1);
        wchar_t text[512]={0};
        GetWindowTextW(findBox,text,512);
        if(text[0])find_apply(TRUE,FALSE);
    }
    InvalidateRect(window,&field,FALSE);
}

static void find_close(void) {
    if(!findOpen)return;
    findOpen=FALSE;
    findHasQuery=FALSE;
    findMatches=0;
    findActive=-1;
    view_find(L"",FALSE,TRUE);
    if(findBox)ShowWindow(findBox,SW_HIDE);
    layout();
    InvalidateRect(window,&field,FALSE);
    if(tabs[activeTab].blank&&newSearch)SetFocus(newSearch);else view_focus();
}

static LRESULT CALLBACK find_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,
    UINT_PTR id,DWORD_PTR data) {
    (void)id; (void)data;
    if(msg==WM_KEYDOWN) {
        if(wp==VK_RETURN) {
            wchar_t text[512]={0};
            GetWindowTextW(findBox,text,512);
            if(text[0])find_apply(FALSE,(GetKeyState(VK_SHIFT)&0x8000)!=0);
            return 0;
        }
        if(wp==VK_ESCAPE) {
            find_close();
            return 0;
        }
    }
    if(msg==WM_CHAR && (wp==VK_RETURN||wp==VK_ESCAPE))return 0;
    return DefSubclassProc(hwnd,msg,wp,lp);
}

static int tab_at(POINT pt){
    for(int i=0;i<tabCount;i++)if(PtInRect(&tabRect[i],pt))return i;
    return -1;
}
static HWND tabSwitcher;
static wchar_t switchQuery[256];
static int switchIds[MAX_TABS], switchCount;
static int switchTypes[MAX_TABS]; // 0=open, 1=closed, 2=history
static wchar_t switchURLs[MAX_TABS][8192];
static int switchSelected, switchOffset;

static BOOL switch_contains(const wchar_t *text,const wchar_t *query) {
    if(!*query)return TRUE;
    wchar_t lowerText[128],lowerQuery[256];
    wcsncpy_s(lowerText,128,text,127);lowerText[127]=0;
    wcsncpy_s(lowerQuery,256,query,255);lowerQuery[255]=0;
    _wcslwr_s(lowerText,128);_wcslwr_s(lowerQuery,256);
    return wcsstr(lowerText,lowerQuery)!=NULL;
}

static void switch_filter(void) {
    switchCount=0;

    // Open tabs.
    for(int i=0;i<tabCount && switchCount<MAX_TABS;i++) {
        wchar_t *title=tabs[i].title;
        if(switch_contains(title,switchQuery) ||
           switch_contains(tabs[i].title,switchQuery)) {
            switchIds[switchCount]=tabs[i].id;
            switchTypes[switchCount]=0;
            switchURLs[switchCount][0]=0;
            switchCount++;
        }
    }

    // Recently closed tabs.
    if(switchCount<MAX_TABS) {
        int closedCount=view_closed_count();
        for(int i=0;i<closedCount && switchCount<MAX_TABS;i++) {
            const wchar_t *url=view_closed_url(i);
            if(switch_contains(url,switchQuery)) {
                switchIds[switchCount]=-(i+1);
                switchTypes[switchCount]=1;
                wcsncpy_s(switchURLs[switchCount],8192,url,_TRUNCATE);
                switchCount++;
            }
        }
    }

    // Persistent window history.
    if(switchCount<MAX_TABS) {
        for(int i=0;i<historyCount && switchCount<MAX_TABS;i++) {
            if(switch_contains(historyURLs[i],switchQuery)) {
                switchIds[switchCount]=-(100+i);
                switchTypes[switchCount]=2;
                wcsncpy_s(switchURLs[switchCount],8192,historyURLs[i],_TRUNCATE);
                switchCount++;
            }
        }
    }

    if(switchSelected>=switchCount)switchSelected= switchCount?switchCount-1:0;
}

static void switch_paint(HWND w) {
    PAINTSTRUCT ps;HDC target=BeginPaint(w,&ps);
    RECT r;GetClientRect(w,&r);int width=r.right,height=r.bottom;
    HDC dc=CreateCompatibleDC(target);HBITMAP bmp=CreateCompatibleBitmap(target,width,height);
    HGDIOBJ old=SelectObject(dc,bmp);
    fill(dc,r,c.bg);

    RECT search=R(S(18),S(18),width-S(36),S(48));
    rounded(dc,search,c.field,c.border,18);
    svg_draw(dc,SVG_SEARCH,search.left+S(14),search.top+S(15),S(18),c.accent);
    wchar_t searchText[270];
    swprintf_s(searchText,270,L"%ls%ls",switchQuery[0]?switchQuery:L"Search open tabs",switchQuery[0]?L"":L"");
    RECT textRect=R(search.left+S(43),search.top,S(search.right-search.left-S(58)),S(48));
    text(dc,textRect,searchText,bodyFont,switchQuery[0]?c.text:c.muted,DT_LEFT);

    int visible=(height-S(82))/S(52);if(visible<1)visible=1;
    int end=switchOffset+visible;if(end>switchCount)end=switchCount;
    for(int i=switchOffset;i<end;i++) {
        int row=i-switchOffset;RECT card=R(S(18),S(82)+row*S(52),width-S(36),S(46));
        BOOL selected=i==switchSelected;
        rounded(dc,card,selected?c.selected:c.card,selected?c.accent:c.border,14);
        int tabIndex=switchTypes[i]==0?index_for(switchIds[i]):-1;
        RECT label=R(card.left+S(14),card.top,S(card.right-card.left-S(28)),S(46));
        const wchar_t *value=L"";
        if(tabIndex>=0)value=tabs[tabIndex].title[0]?tabs[tabIndex].title:L"New tab";
        else value=switchURLs[i];
        text(dc,label,value,bodyFont,selected?c.accent:c.text,DT_LEFT);
    }
    if(!switchCount) {
        RECT empty=R(S(18),S(82),width-S(36),S(70));
        text(dc,empty,L"No matching tabs",bodyFont,c.muted,DT_CENTER);
    }
    BitBlt(target,0,0,width,height,dc,0,0,SRCCOPY);
    SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);EndPaint(w,&ps);
}

static LRESULT CALLBACK tab_switcher_proc(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
    switch(msg) {
    case WM_CREATE: {
        HRGN region=CreateRoundRectRgn(0,0,621,421,S(24),S(24));
        if(region){SetWindowRgn(w,region,TRUE);}
        return 0;
    }
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:switch_paint(w);return 0;
    case WM_KEYDOWN:
        if(wp==VK_ESCAPE){DestroyWindow(w);return 0;}
        if(wp==VK_RETURN){
            if(switchCount&&switchSelected>=0) {
                if(switchTypes[switchSelected]==0)tab_select(index_for(switchIds[switchSelected]));
                else if(switchURLs[switchSelected][0]){toggle_history(FALSE);open_page(switchURLs[switchSelected]);view_focus();}
            }
            DestroyWindow(w);return 0;
        }
        if(wp==VK_DOWN||wp==VK_UP){
            if(switchCount){switchSelected=(switchSelected+(wp==VK_DOWN?1:-1)+switchCount)%switchCount;if(switchSelected<switchOffset)switchOffset=switchSelected;if(switchSelected>=switchOffset+5)switchOffset=switchSelected-4;InvalidateRect(w,&panel,FALSE);}return 0;
        }
        break;
    case WM_CHAR:
        if(wp==VK_BACK) {if(switchQuery[0])switchQuery[wcslen(switchQuery)-1]=0;}
        else if(wp>=32 && wcslen(switchQuery)<255) {size_t n=wcslen(switchQuery);switchQuery[n]=(wchar_t)wp;switchQuery[n+1]=0;}
        switchFilterError: switch_filter();switchOffset=0;switchSelected=0;InvalidateRect(w,&panel,FALSE);return 0;
    case WM_ACTIVATE:
        if(LOWORD(wp)==WA_INACTIVE){DestroyWindow(w);}
        return 0;
    case WM_LBUTTONUP:{
        POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};int visible=6;if(visible<1)visible=1;
        for(int i=switchOffset;i<switchOffset+visible&&i<switchCount;i++){RECT card=R(S(18),S(82)+(i-switchOffset)*S(52),0,0);card.right=S(620)-S(36);card.bottom=card.top+S(46);if(PtInRect(&card,p)){if(switchTypes[i]==0)tab_select(index_for(switchIds[i]));else if(switchURLs[i][0]){toggle_history(FALSE);open_page(switchURLs[i]);view_focus();}DestroyWindow(w);break;}}return 0;}
    case WM_DESTROY:tabSwitcher=NULL;return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}

static void tab_switcher_show(void) {
    if(tabSwitcher&&IsWindow(tabSwitcher)){SetFocus(tabSwitcher);return;}
    static ATOM atom=0;if(!atom){WNDCLASSEXW wc={sizeof(wc)};wc.lpfnWndProc=tab_switcher_proc;wc.hInstance=GetModuleHandleW(NULL);wc.lpszClassName=L"SearchWV.TabSwitcher";wc.hCursor=LoadCursorW(NULL,IDC_ARROW);wc.style=CS_DROPSHADOW;atom=RegisterClassExW(&wc);}
    switchQuery[0]=0;switchSelected=0;switchOffset=0;switch_filter();
    RECT r;GetClientRect(window,&r);POINT origin={};ClientToScreen(window,&origin);
    int width=S(620),height=S(420);int x=origin.x+(r.right-width)/2,y=origin.y+(r.bottom-height)/2;
    tabSwitcher=CreateWindowExW(WS_EX_TOOLWINDOW,L"SearchWV.TabSwitcher",L"Switch tabs",WS_POPUP,x,y,width,height,window,NULL,GetModuleHandleW(NULL),NULL);
    if(!tabSwitcher)return;ShowWindow(tabSwitcher,SW_SHOW);SetActiveWindow(tabSwitcher);SetFocus(tabSwitcher);UpdateWindow(tabSwitcher);
}

void browser_tab_list(POINT pt){
    HMENU m=CreatePopupMenu();
    int ids[MAX_TABS],n=tabCount;
    for(int i=0;i<n;i++){
        ids[i]=tabs[i].id;
        wchar_t label[150];swprintf_s(label,150,L"%ls%ls",tabs[i].pinned?L"* ":L"",tabs[i].title);
        for(wchar_t *p=label;*p;p++)if(*p=='&'||*p<32)*p=' ';
        AppendMenuW(m,MF_STRING|(i==activeTab?MF_CHECKED:0),1+i,label);
    }
    int k=(int)swv_menu_pick(m,window,pt)-1;
    DestroyMenu(m);
    if(k>=0&&k<n)tab_select(index_for(ids[k]));
}
static void move_tab(int from,int to){
    if(from==to||from<0||to<0||from>=tabCount||to>=tabCount)return;
    if(tabs[from].pinned!=tabs[to].pinned)return;
    int current=tabs[activeTab].id;
    TabModel item=tabs[from];
    if(from<to)memmove(tabs+from,tabs+from+1,(to-from)*sizeof(item));
    else memmove(tabs+to+1,tabs+to,(from-to)*sizeof(item));
    tabs[to]=item;activeTab=index_for(current);
    layout();InvalidateRect(window,NULL,FALSE);
}
static void toggle_pin(int i){
    int dest=0;
    while(dest<tabCount&&tabs[dest].pinned)++dest;
    if(tabs[i].pinned)--dest;
    move_tab(i,dest);
    tabs[dest].pinned=!tabs[dest].pinned;
    InvalidateRect(window,NULL,FALSE);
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
        if(full)return DefWindowProcW(hwnd,msg,wp,lp);
        MINMAXINFO *m=(MINMAXINFO*)lp;
        MONITORINFO info={sizeof(info)};

        if(GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&info)) {
            m->ptMaxPosition.x=info.rcWork.left-info.rcMonitor.left;
            m->ptMaxPosition.y=info.rcWork.top-info.rcMonitor.top;
            m->ptMaxSize.x=info.rcWork.right-info.rcWork.left;
            m->ptMaxSize.y=info.rcWork.bottom-info.rcWork.top;
        }

        m->ptMinTrackSize.x=S(720);
        m->ptMinTrackSize.y=S(440);
        return 0;
    }

    case WM_NCHITTEST: {
        if(full)return HTCLIENT;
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
        history_load();
        if(privateWindow)folder[0]=0;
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

        historySearch=CreateWindowExW(0,L"EDIT",L"",
            WS_CHILD|WS_TABSTOP|ES_AUTOHSCROLL,
            0,0,0,0,hwnd,NULL,GetModuleHandleW(NULL),NULL);
        if(historySearch){
            SendMessageW(historySearch,WM_SETFONT,(WPARAM)bodyFont,TRUE);
            SendMessageW(historySearch,EM_SETLIMITTEXT,255,0);
            SendMessageW(historySearch,EM_SETCUEBANNER,TRUE,(LPARAM)L"Search history");
        }

        findBox=CreateWindowExW(0,L"EDIT",L"",
            WS_CHILD|WS_TABSTOP|ES_AUTOHSCROLL|ES_LEFT,
            0,0,0,0,hwnd,NULL,GetModuleHandleW(NULL),NULL);

        if(findBox) {
            SendMessageW(findBox,WM_SETFONT,(WPARAM)bodyFont,TRUE);
            SendMessageW(findBox,EM_SETLIMITTEXT,511,0);
            SendMessageW(findBox,EM_SETCUEBANNER,TRUE,(LPARAM)L"Find in page");
            SetWindowSubclass(findBox,find_proc,3,0);
        }

        if(restoreCount>0) {
            tabCount=restoreCount;
            nextTabId=restoreCount+1;
            activeTab=0;
            for(int i=0;i<restoreCount;i++) {
                ZeroMemory(&tabs[i],sizeof(TabModel));
                tabs[i].id=i+1;
                tabs[i].blank=FALSE;
                wcsncpy_s(tabs[i].title,128,restoreURL[i],_TRUNCATE);
            }
        }

        cue();
        layout();
        return 0;

    case WM_ACTIVATE:
        if(LOWORD(wp)!=WA_INACTIVE&&window){view_refresh_quick();layout();InvalidateRect(hwnd,NULL,FALSE);}
        view_activation(LOWORD(wp)!=WA_INACTIVE);
        swv_perf_poll(perf_page());
        break;
    case WM_SIZE:
        if(wp==SIZE_MINIMIZED){view_visible(FALSE);return 0;}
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
        HDC target=BeginPaint(hwnd,&ps);
        RECT client;GetClientRect(hwnd,&client);
        int width=client.right-client.left,height=client.bottom-client.top;
        HDC dc=CreateCompatibleDC(target);
        HBITMAP bitmap=dc?CreateCompatibleBitmap(target,width,height):NULL;
        HGDIOBJ old=dc&&bitmap?SelectObject(dc,bitmap):NULL;
        if(dc&&bitmap&&old){
            paint(hwnd,dc);
            BitBlt(target,ps.rcPaint.left,ps.rcPaint.top,
                ps.rcPaint.right-ps.rcPaint.left,ps.rcPaint.bottom-ps.rcPaint.top,
                dc,ps.rcPaint.left,ps.rcPaint.top,SRCCOPY);
            SelectObject(dc,old);
        }else if(dc){
            paint(hwnd,target);
        }
        if(bitmap)DeleteObject(bitmap);
        if(dc)DeleteDC(dc);
        EndPaint(hwnd,&ps);
        return 0;
    }

    case WM_KEYDOWN:
        if(settings&&(wp==VK_NEXT||wp==VK_PRIOR||wp==VK_DOWN||wp==VK_UP)){
            int delta=(wp==VK_NEXT||wp==VK_PRIOR)?S(260):S(40);
            scrollSettings+=wp==VK_UP||wp==VK_PRIOR?-delta:delta;
            if(scrollSettings>scrollMax)scrollSettings=scrollMax;
            if(scrollSettings<0)scrollSettings=0;
            InvalidateRect(hwnd,&panel,FALSE);return 0;
        }
        break;
    case WM_MOUSEWHEEL:
        if(settings){
            scrollSettings-=MulDiv(GET_WHEEL_DELTA_WPARAM(wp),S(75),WHEEL_DELTA);
            if(scrollSettings<0)scrollSettings=0;
            if(scrollSettings>scrollMax)scrollSettings=scrollMax;
            hot=A_NONE;InvalidateRect(hwnd,&panel,FALSE);return 0;
        }
        break;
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

    case WM_MBUTTONUP:{
        POINT pt={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        if(!full)tab_remove(tab_at(pt));
        return 0;
    }
    case WM_RBUTTONUP:{
        POINT pt={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        int i=tab_at(pt);
        if(full||i<0)return 0;
        int id=tabs[i].id;
        HMENU menu=CreatePopupMenu();
        AppendMenuW(menu,MF_STRING,1,L"New tab");
        AppendMenuW(menu,MF_STRING,2,tabs[i].muted?L"Unmute tab":L"Mute tab");
        AppendMenuW(menu,MF_STRING,3,L"Reopen closed tab");
        AppendMenuW(menu,MF_STRING,4,L"Move left");
        AppendMenuW(menu,MF_STRING,5,L"Move right");
        AppendMenuW(menu,MF_STRING,7,tabs[i].pinned?L"Unpin tab":L"Pin tab");
        AppendMenuW(menu,MF_STRING,6,L"Close tab");
        ClientToScreen(hwnd,&pt);
        int cmd=(int)swv_menu_pick(menu,hwnd,pt);
        DestroyMenu(menu);i=index_for(id);
        if(i<0)return 0;
        if(cmd==1)action(A_NEW_TAB);
        if(cmd==2)view_mute(id);
        if(cmd==3)action(A_REOPEN);
        if(cmd==4)move_tab(i,i-1);
        if(cmd==5)move_tab(i,i+1);
        if(cmd==6)tab_remove(i);
        if(cmd==7)toggle_pin(i);
        return 0;
    }
    case WM_CAPTURECHANGED:dragging=-1;pressed=A_NONE;return 0;
    case WM_LBUTTONDOWN: {
        POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        if(full&&!tabs[activeTab].blank)return 0;
        pressed=hit_test(p);
        dragging=pressed>=TAB_PICK&&pressed<TAB_PICK+tabCount?tabs[pressed-TAB_PICK].id:-1;
        dragStart=p;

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
        int from=index_for(dragging),to=tab_at(p);
        if(from>=0&&to>=0&&from!=to&&abs(p.x-dragStart.x)>S(4)){
            ReleaseCapture();move_tab(from,to);return 0;
        }
        pressed=A_NONE;

        if(historyPage&&PtInRect(&historyClearRect,p)){
            historyCount=0;
            history_save();
            scrollSettings=0;
            InvalidateRect(hwnd,NULL,FALSE);
            if(GetCapture()==hwnd)ReleaseCapture();
            return 0;
        }
        if(historyPage){
            for(int i=0;i<HISTORY_LIMIT;i++){
                if(!IsRectEmpty(&historyRowRect[i])&&PtInRect(&historyRowRect[i],p)){
                    if(i>=0&&i<historyCount){toggle_history(FALSE);open_page(historyURLs[i]);view_focus();}
                    if(GetCapture()==hwnd)ReleaseCapture();
                    return 0;
                }
            }
        }

        if(GetCapture()==hwnd)ReleaseCapture();
        if(a && a==previous)action(a);

        return 0;
    }



    case SWV_ACTION:
        action((int)wp);
        return 0;

    case SWV_ERROR:
        swvp_dialog(hwnd,L"WebView2 failed to initialize. Check the Evergreen Runtime.",
            L"Search WV",MB_OK|MB_ICONERROR);
        return 0;

    case SWV_TAB_CLOSED:
        for(int i=0;i<tabCount;++i)
            if(tabs[i].id==(int)wp) {
                tab_remove(i);
                break;
            }
        return 0;

    case SWV_FIND:
        findMatches=(int)wp;
        findActive=(int)lp;
        if(window)InvalidateRect(window,&field,FALSE);
        return 0;

    case SWV_OPEN: {
        wchar_t *url=(wchar_t*)lp;
        if(url) {
            browser_open(url);
            CoTaskMemFree(url);
        }
        return 0;
    }

    case WM_COMMAND:
        if((HWND)lp==historySearch && HIWORD(wp)==EN_CHANGE) {
            GetWindowTextW(historySearch,historyQuery,256);
            scrollSettings=0;
            InvalidateRect(hwnd,NULL,FALSE);
            return 0;
        }
        if((HWND)lp==findBox && HIWORD(wp)==EN_CHANGE) {
            find_apply(TRUE,FALSE);
            return 0;
        }
        break;

    case SWV_RECOVER:view_recover((int)wp,(int)lp);return 0;
    case SWV_FINALIZE:view_finish_close();return 0;
    case SWV_DATA_DONE:settings_data_done((int)wp,(int)lp!=0);return 0;
    case SWV_NOTICE:
        if(wp==5){swvp_dialog(hwnd,L"Permission updated. Reload the site to apply.",L"Search WV",MB_ICONINFORMATION);return 0;}
        swvp_dialog(hwnd,wp==1?L"128 tabs open. Close a tab or use Ctrl+N.":
            wp==2?L"The saved password vault is unavailable in private windows.":
            wp==3?L"Could not update this permission.":
            wp==4?L"Automatic recovery paused after repeated failures. Reload or reopen the tab.":
            L"Session cleanup was incomplete. Some temporary files or browsing data may remain.",
            L"Search WV",MB_ICONWARNING);return 0;
    case WM_TIMER:
        if(wp==SWV_CLEAN_WAIT){view_maintenance();return 0;}
        if(wp==SWV_ADAPTIVE_TIMER) {
            BOOL dashboard=perf_page();

            swv_perf_poll(dashboard);

            UINT interval=dashboard?2000:5000;
            SetTimer(hwnd,SWV_ADAPTIVE_TIMER,interval,NULL);
            if(dashboard&&!IsIconic(hwnd))
                InvalidateRect(hwnd,NULL,FALSE);

            return 0;
        }
        if(wp==SWV_CLOSE_TIMER){KillTimer(hwnd,SWV_CLOSE_TIMER);view_timeout();}
        return 0;

    case WM_CLOSE:
        KillTimer(hwnd,SWV_ADAPTIVE_TIMER);
        accounts_close();
        view_close();
        return 0;

    case SWV_CLOSED:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        for(int i=0;i<tabCount;i++)if(tabs[i].icon)DestroyIcon(tabs[i].icon);
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd,msg,wp,lp);
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE previous,PWSTR cmd,int show) {
    (void)previous;
    privateWindow=cmd&&!_wcsicmp(cmd,L"--private");

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    if(FAILED(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED)))
        return 1;

    svg_init();

    wchar_t launchUrl[8192]={0};
    {
        int argc=0;
        LPWSTR *args=CommandLineToArgvW(GetCommandLineW(),&argc);
        if(args&&argc==2&&wcslen(args[1])<8192&&
           (!_wcsnicmp(args[1],L"https://",8)||!_wcsnicmp(args[1],L"http://",7)))
            wcscpy_s(launchUrl,8192,args[1]);
        if(args)LocalFree(args);
    }

    restoreCount=0;
    if(!privateWindow) {
        if(view_session_load(restoreBuffer,262144)>0) {
            wchar_t *p=restoreBuffer;
            while(*p&&restoreCount<32) {
                wchar_t *line=p;
                while(*p&&*p!=L'\n')++p;
                if(*p)*p++=0;
                if(*line&&wcslen(line)<8192&&
                   (!_wcsnicmp(line,L"https://",8)||
                    !_wcsnicmp(line,L"http://",7)||
                    !_wcsnicmp(line,L"ftp://",6)))
                    restoreURL[restoreCount++]=line;
            }
        }
    }

    WNDCLASSW wc={0};
    wc.lpfnWndProc=proc;
    wc.hInstance=instance;
    wc.hCursor=LoadCursorW(NULL,IDC_ARROW);
    wc.lpszClassName=L"SearchWV.Native";
    wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(IDI_SEARCHWV));
    wc.style=CS_DBLCLKS;

    if(!RegisterClassW(&wc))return 1;

    HWND hwnd=CreateWindowExW(0,wc.lpszClassName,privateWindow?L"Search WV - Private":L"Search WV",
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

    experimental=(swvMode&1)!=0 ||
        (cmd && !_wcsicmp(cmd,L"--experiments"));

    {
        DWORD gaming[P_COUNT]={0};

        gaming[P_START]=0;
        gaming[P_IDLE]=2;
        gaming[P_KEEP]=0;
        gaming[P_MEMORY]=1;
        gaming[P_LIMIT]=1;
        gaming[P_TRANSLATE]=1;
        gaming[P_HINTS]=1;

        if(P_COUNT>7) {
            gaming[P_COUNT-1]=1;
        }

        view_tuning(
            (swvMode&2)?gaming:tuning,
            experimental
        );
    }
    swv_perf_init();

    SetTimer(hwnd,SWV_ADAPTIVE_TIMER,5000,NULL);

    if(restoreCount>0) {
        if(!view_create(hwnd,restoreURL[0]))
            PostMessageW(hwnd,SWV_ERROR,0,0);
        for(int i=1;i<restoreCount;i++)
            view_new_tab(tabs[i].id,restoreURL[i]);
        view_select_tab(tabs[activeTab].id);
    } else if(!view_create(hwnd,L"about:blank"))
        PostMessageW(hwnd,SWV_ERROR,0,0);

    layout();InvalidateRect(hwnd,NULL,FALSE);
    if(launchUrl[0]&&restoreCount>0) {
        browser_open(launchUrl);
    } else if(launchUrl[0]) {
        SetWindowTextW(address,launchUrl);open_page(launchUrl);view_focus();
    } else if(!IsIconic(hwnd)) {
        if(restoreCount>0)view_focus();
        else SetFocus(newSearch?newSearch:address);
    }
    MSG msg={0};

    while(GetMessageW(&msg,NULL,0,0)>0) {
        if(accounts_message(&msg))continue;
        if(msg.message==WM_KEYDOWN || msg.message==WM_SYSKEYDOWN) {
            int ctrl=GetKeyState(VK_CONTROL)&0x8000;
            int alt=GetKeyState(VK_MENU)&0x8000;

            int shift=GetKeyState(VK_SHIFT)&0x8000;
            int special=msg.wParam==VK_F11?A_FULL:
                msg.wParam==VK_ESCAPE?(full?A_FULL:A_STOP):
                ctrl&&shift&&msg.wParam=='T'?A_REOPEN:
                ctrl&&msg.wParam=='N'?(shift?A_PRIVATE:A_WINDOW):
                ctrl&&msg.wParam=='H'?A_HISTORY:
                ctrl&&msg.wParam=='J'?A_DOWNLOAD:
                ctrl&&msg.wParam=='D'?A_BOOKMARK:
                ctrl&&shift&&msg.wParam=='B'?A_BOOKS:A_NONE;
            if(special){action(special);continue;}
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

            if(ctrl && msg.wParam=='F') {
                action(A_FIND);
                continue;
            }

            if(ctrl && shift && msg.wParam=='R') {
                action(A_READER);
                continue;
            }

            if(ctrl && shift && msg.wParam=='A') {
                action(A_TAB_SWITCHER);
                continue;
            }

            if(ctrl && (msg.wParam==VK_OEM_PLUS||msg.wParam==VK_ADD||msg.wParam=='=')) {
                action(A_ZOOM_IN);
                continue;
            }

            if(ctrl && (msg.wParam==VK_OEM_MINUS||msg.wParam==VK_SUBTRACT||msg.wParam=='-')) {
                action(A_ZOOM_OUT);
                continue;
            }

            if(ctrl && (msg.wParam=='0'||msg.wParam==VK_NUMPAD0)) {
                action(A_ZOOM_RESET);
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
    swvd_shutdown();
    CoUninitialize();

    return (int)msg.wParam;
}

BOOL swv_dark_mode(void){return is_dark();}
