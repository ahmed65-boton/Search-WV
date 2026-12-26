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
    SVG_FOLDER, SVG_CHECK, SVG_SYSTEM, SVG_LIGHT, SVG_DARK, SVG_PLUS,
    SVG_SHIELD, SVG_TRASH, SVG_INFO, SVG_CLOCK
};

enum {
    A_NONE, A_BACK, A_FORWARD, A_RELOAD, A_HOME,
    A_DOWNLOAD, A_SETTINGS, A_MINIMIZE, A_MAXIMIZE, A_CLOSE,
    A_SYSTEM, A_LIGHT, A_DARK, A_GOOGLE, A_DDG,
    A_FOLDER, A_RESET, A_FOCUS, A_NEW_TAB, A_CLOSE_TAB, A_NEXT_TAB, A_PREV_TAB, A_ACCOUNTS, A_PERF, A_P0, A_P1, A_P2, A_P3, A_P4, A_P5, A_P6, A_SWV_EXPERIMENTS, A_SWV_GAME, A_SWV_SCROLL, A_ADAPTIVE, A_MENU, A_INFO, A_REOPEN, A_FULL, A_WINDOW, A_PRIVATE,
    A_BOOKMARK, A_HISTORY, A_BOOKS, A_STOP, A_LINK0,A_LINK1,A_LINK2,A_LINK3,A_LINK4,A_LINK5,
    A_FIND, A_ZOOM_IN, A_ZOOM_OUT, A_ZOOM_RESET,
    A_READER, A_TAB_SWITCHER, A_UPDATE, A_CACHE, A_DELETE,
    A_NAV_GENERAL, A_NAV_PERFORMANCE, A_NAV_DOWNLOADS, A_NAV_DATA, A_NAV_UPDATES, A_NAV_ABOUT,
    A_CLEAR_HISTORY, A_CLEAR_CACHE, A_CLEAR_DOWNLOADS, A_CLEAR_SITES, A_CLEAR_WINDOW,
    A_COUNT
};

enum {
    SWV_CLEAR_PASSWORDS=1,
    SWV_CLEAR_SITES=2,
    SWV_CLEAR_CACHE=3,
    SWV_CLEAR_HISTORY=4,
    SWV_CLEAR_DOWNLOAD_HISTORY=5
};

enum { P_START, P_IDLE, P_KEEP, P_MEMORY, P_LIMIT, P_TRANSLATE, P_HINTS, P_COUNT };
#define SWV_RECOVER (WM_APP+31)
#define SWV_NOTICE (WM_APP+32)
#define SWV_FINALIZE (WM_APP+33)
#define SWV_DATA_DONE (WM_APP+34)
#define SWV_CLEAN_WAIT 993
BOOL swv_private(void);
void view_menu(int action,POINT point);
void view_recover(int id,int whole);
void view_maintenance(void);
void view_timeout(void);
void view_keep_closed(int id);
void view_mute(int id);
void view_stop(void);
void browser_open(const wchar_t *url);
void browser_indicator(int id,BOOL busy);
void browser_icon(int id,HICON icon);
void browser_muted(int id,BOOL muted);
void view_activation(BOOL value);
void view_tuning(const DWORD *options,BOOL experimental);
void browser_tab_list(POINT pt);
const wchar_t* view_quick(int i,BOOL title);
void view_refresh_quick(void);
int view_closed_count(void);
const wchar_t* view_closed_url(int index);

#define SWV_ADAPTIVE_TIMER 0x53574131

void swv_perf_init(void);
void swv_perf_poll(BOOL dashboard);
void swv_perf_toggle(void);

BOOL swv_perf_enabled(void);
const wchar_t* swv_perf_status(void);
const wchar_t* swv_perf_stats(void);

#define SWV_ACTION (WM_APP + 10)
#define SWV_ERROR      (WM_APP + 11)
#define SWV_CLOSED     (WM_APP + 12)
#define SWV_TAB_CLOSED (WM_APP + 13)
#define SWV_FIND       (WM_APP + 14)
#define SWV_OPEN       (WM_APP + 15)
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
void view_zoom(int direction);
void view_find(const wchar_t *term,BOOL backwards,BOOL restart);
void view_reader_toggle(void);
BOOL view_reader_enabled(void);
int view_session_load(wchar_t *buffer,int capacity);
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
void view_clear_window_history(void);
void swvd_clear_history(void);

#ifdef __cplusplus
}
#endif
