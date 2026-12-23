#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "swv_menu.h"
#include "ui.h"

#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"user32.lib")

namespace swvm {

struct Palette {
    COLORREF panel, border, hover, text, muted, accent;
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
            RGB(20,29,33),
            RGB(39,49,54),
            RGB(36,48,53),
            RGB(220,230,232),
            RGB(133,151,156),
            RGB(134,187,175)
        };

    return {
        RGB(255,255,255),
        RGB(216,224,226),
        RGB(225,234,236),
        RGB(27,39,43),
        RGB(100,117,123),
        RGB(35,117,102)
    };
}

struct Item {
    UINT id = 0;
    std::wstring label;
    std::wstring shortcut;
    bool separator = false;
    bool disabled = false;
    bool checked = false;
    int submenu = -1;
};

struct Menu {
    std::vector<Item> items;
};

struct Data {
    std::vector<Menu> menus;
};

struct Metrics {
    int width = 0;
    int height = 0;
    std::vector<int> heights;
};

struct Row {
    int index = -1;
    RECT rect{};
};

struct Panel {
    int menu = 0;
    RECT rect{}; // screen coordinates
    int height = 0;
    int scroll = 0;
    int maxScroll = 0;
    int hot = -1;
    int selected = -1;
    int parentItem = -1;
    std::vector<Row> rows;
};

struct State {
    Data data;
    std::vector<Metrics> metrics;
    std::vector<Panel> panels;

    HWND window = nullptr;
    HWND owner = nullptr;
    int dpi = 96;

    int x = 0, y = 0, width = 0, height = 0;
    RECT work{};

    Palette colors{};
    HFONT labelFont = nullptr;
    HFONT shortcutFont = nullptr;

    UINT result = 0;
    bool finished = false;
    bool pressed = false;
    int pressPanel = -1;
    int pressItem = -1;

    ~State() {
        if (labelFont) DeleteObject(labelFont);
        if (shortcutFont) DeleteObject(shortcutFont);
    }
};

static int S(const State& s,int value) {
    return MulDiv(value,s.dpi,96);
}

static std::wstring clean_text(const wchar_t *raw) {
    std::wstring value;

    if (!raw)
        return value;

    for (const wchar_t *p=raw; *p; ++p) {
        if (*p==L'&' && p[1]==L'&') {
            value += L'&';
            ++p;
        }
        else if (*p==L'\r' || *p==L'\n')
            value += L' ';
        else if (*p==L'&')
            continue;
        else
            value += *p;
    }

    size_t first = value.find_first_not_of(L' ');
    if (first==std::wstring::npos)
        return {};
    size_t last = value.find_last_not_of(L' ');
    return value.substr(first,last-first+1);
}

static int parse_menu(HMENU menu,Data& data) {
    int index = int(data.menus.size());
    data.menus.emplace_back();

    if (!menu)
        return index;

    int count = GetMenuItemCount(menu);
    if (count<0)
        return index;

    for (int i=0;i<count;++i) {
        UINT state = GetMenuState(menu,UINT(i),MF_BYPOSITION);
        if (state==UINT(-1))
            continue;

        wchar_t raw[1024] = {};
        GetMenuStringW(menu,UINT(i),raw,1024,MF_BYPOSITION);

        Item item;
        item.separator = (state & MF_SEPARATOR)!=0;
        item.disabled = (state & (MF_GRAYED|MF_DISABLED))!=0;
        item.checked = (state & MF_CHECKED)!=0;

        if (!item.separator) {
            std::wstring text = clean_text(raw);
            size_t tab = text.find(L'\t');
            if (tab!=std::wstring::npos) {
                item.label = text.substr(0,tab);
                item.shortcut = text.substr(tab+1);
            }
            else
                item.label = text;

            HMENU sub = GetSubMenu(menu,i);
            if (sub) {
                item.id = 0;
                item.submenu = parse_menu(sub,data);
            }
            else {
                item.id = GetMenuItemID(menu,UINT(i));
                if (item.id==UINT(-1))
                    item.id = 0;
                if (item.id==0)
                    item.disabled = true;
            }
        }

        data.menus[index].items.push_back(std::move(item));
    }

    return index;
}

static HFONT make_font(int dpi,int size,int weight) {
    return CreateFontW(
        -MulDiv(size,dpi,96),0,0,0,weight,
        FALSE,FALSE,FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY,
        DEFAULT_PITCH,
        L"Segoe UI"
    );
}

static HFONT usable(HFONT font) {
    return font?font:HFONT(GetStockObject(DEFAULT_GUI_FONT));
}

static SIZE measure_text(HDC dc,HFONT font,const std::wstring& value) {
    SIZE size{};
    if (value.empty())
        return size;

    HGDIOBJ old = SelectObject(dc,usable(font));
    GetTextExtentPoint32W(
        dc,value.c_str(),int(value.size()),&size
    );
    SelectObject(dc,old);
    return size;
}

static void compute_metrics(State& s) {
    s.metrics.assign(s.data.menus.size(),Metrics{});

    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc)
        return;

    int padY = S(s,7);
    int rowHeight = S(s,34);
    int separatorHeight = S(s,9);
    int labelLeft = S(s,40);
    int rightPad = S(s,15);

    for (size_t m=0;m<s.data.menus.size();++m) {
        Metrics metrics;
        metrics.width = S(s,250);
        metrics.height = padY*2;

        const auto& items = s.data.menus[m].items;
        metrics.heights.reserve(items.size());

        for (const auto& item : items) {
            int height = item.separator ? separatorHeight : rowHeight;
            metrics.heights.push_back(height);
            metrics.height += height;

            if (item.separator)
                continue;

            int rowWidth =
                labelLeft + measure_text(dc,s.labelFont,item.label).cx + rightPad;

            if (!item.shortcut.empty())
                rowWidth += S(s,28) +
                    measure_text(dc,s.shortcutFont,item.shortcut).cx;

            if (item.submenu>=0)
                rowWidth += S(s,18) + S(s,14);

            metrics.width = std::max(metrics.width,rowWidth);
        }

        metrics.width = std::min(metrics.width,S(s,560));
        s.metrics[m] = std::move(metrics);
    }

    DeleteDC(dc);
}

static bool selectable(const Item& item) {
    return !item.separator && !item.disabled;
}

static int first_selectable(const State& s,int menu) {
    const auto& items = s.data.menus[menu].items;
    for (size_t i=0;i<items.size();++i)
        if (selectable(items[i]))
            return int(i);
    return -1;
}

static int last_selectable(const State& s,int menu) {
    const auto& items = s.data.menus[menu].items;
    for (int i=int(items.size())-1;i>=0;--i)
        if (selectable(items[i]))
            return i;
    return -1;
}

static void update_rows(State& s,Panel& panel) {
    const auto& heights = s.metrics[panel.menu].heights;
    int padY = S(s,7);
    int contentHeight = std::max(0,panel.height-padY*2);
    int count = int(heights.size());

    if (!count) {
        panel.maxScroll = 0;
        panel.scroll = 0;
        panel.rows.clear();
        return;
    }

    int maxScroll = 0;
    int sum = 0;

    for (int i=count-1;i>=0;--i) {
        if (sum+heights[i]<=contentHeight) {
            sum += heights[i];
            maxScroll = i;
        }
        else
            break;
    }

    panel.maxScroll = maxScroll;
    panel.scroll = std::clamp(panel.scroll,0,panel.maxScroll);
    panel.rows.clear();

    int y = panel.rect.top + padY;
    int bottom = panel.rect.bottom - padY;

    for (int i=panel.scroll;i<count;++i) {
        int height = heights[i];
        if (y+height>bottom)
            break;

        panel.rows.push_back({
            i,
            {panel.rect.left,y,panel.rect.right,y+height}
        });
        y += height;
    }
}

static void update_window(State& s) {
    if (!IsWindow(s.window) || s.panels.empty())
        return;

    int left = INT_MAX, top = INT_MAX, right = INT_MIN, bottom = INT_MIN;

    for (const auto& panel : s.panels) {
        left = std::min(left,int(panel.rect.left));
        top = std::min(top,int(panel.rect.top));
        right = std::max(right,int(panel.rect.right));
        bottom = std::max(bottom,int(panel.rect.bottom));
    }

    s.x = left;
    s.y = top;
    s.width = right-left;
    s.height = bottom-top;

    HRGN region = CreateRectRgn(0,0,0,0);
    if (!region)
        return;

    int radius = S(s,22);

    for (const auto& panel : s.panels) {
        HRGN piece = CreateRoundRectRgn(
            int(panel.rect.left)-left,
            int(panel.rect.top)-top,
            int(panel.rect.right)-left+1,
            int(panel.rect.bottom)-top+1,
            radius,radius
        );
        if (piece) {
            CombineRgn(region,region,piece,RGN_OR);
            DeleteObject(piece);
        }
    }

    SetWindowPos(
        s.window,nullptr,s.x,s.y,s.width,s.height,
        SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOOWNERZORDER
    );

    if (!SetWindowRgn(s.window,region,TRUE))
        DeleteObject(region);

    InvalidateRect(s.window,nullptr,FALSE);
}

static int item_row_top(const State& s,const Panel& panel,int item) {
    int y = panel.rect.top + S(s,7);
    const auto& heights = s.metrics[panel.menu].heights;

    for (int i=panel.scroll;i<item && i<int(heights.size());++i)
        y += heights[i];

    return y;
}

static void ensure_visible(State& s,Panel& panel,int index) {
    const auto& heights = s.metrics[panel.menu].heights;
    if (index<0 || index>=int(heights.size()))
        return;

    int padY = S(s,7);
    int contentHeight = std::max(1,panel.height-padY*2);

    if (index<panel.scroll)
        panel.scroll = index;
    else {
        int sum = 0;
        for (int i=panel.scroll;i<=index;++i)
            sum += heights[i];

        if (sum>contentHeight) {
            int start = panel.scroll;
            while (start<index) {
                int total = 0;
                for (int i=start;i<=index;++i)
                    total += heights[i];
                if (total<=contentHeight)
                    break;
                ++start;
            }
            panel.scroll = start;
        }
    }

    panel.scroll = std::clamp(panel.scroll,0,panel.maxScroll);
    update_rows(s,panel);
}

static void finish(State *s,UINT result) {
    if (!s || s->finished)
        return;

    s->finished = true;
    s->result = result;

    if (IsWindow(s->window))
        DestroyWindow(s->window);
}

static void open_submenu(
    State& s,
    int parentIndex,
    int itemIndex,
    bool selectFirst
) {
    if (parentIndex<0 || parentIndex>=int(s.panels.size()))
        return;

    const Item& parentItem =
        s.data.menus[s.panels[parentIndex].menu].items[itemIndex];

    if (!selectable(parentItem) || parentItem.submenu<0)
        return;

    if (parentIndex+1<int(s.panels.size())) {
        Panel& open = s.panels[parentIndex+1];

        if (open.menu==parentItem.submenu && open.parentItem==itemIndex) {
            if (selectFirst) {
                int first = first_selectable(s,open.menu);
                if (first>=0) {
                    open.selected = first;
                    ensure_visible(s,open,first);
                    InvalidateRect(s.window,nullptr,FALSE);
                }
            }
            return;
        }

        s.panels.resize(parentIndex+1);
    }

    const Metrics& metrics = s.metrics[parentItem.submenu];
    int padY = S(s,7);
    int maxHeight = std::max(
        S(s,96),int(s.work.bottom-s.work.top)-S(s,16)
    );
    int width = metrics.width;
    int height = std::min(metrics.height,maxHeight);

    const Panel& parent = s.panels[parentIndex];
    int rowTop = item_row_top(s,parent,itemIndex);

    int x = int(parent.rect.right)-S(s,1);
    if (x+width>int(s.work.right))
        x = int(parent.rect.left)-width+S(s,1);

    x = std::max(int(s.work.left),x);
    if (x+width>int(s.work.right))
        x = std::max(int(s.work.left),int(s.work.right)-width);

    int y = rowTop-padY;
    if (y+height>int(s.work.bottom))
        y = int(s.work.bottom)-height;
    y = std::max(int(s.work.top),y);

    Panel panel;
    panel.menu = parentItem.submenu;
    panel.parentItem = itemIndex;
    panel.height = height;
    panel.rect = {x,y,x+width,y+height};

    update_rows(s,panel);

    if (selectFirst) {
        int first = first_selectable(s,panel.menu);
        if (first>=0) {
            panel.selected = first;
            ensure_visible(s,panel,first);
        }
    }

    s.panels.push_back(std::move(panel));
    update_window(s);
}

static int panel_at(const State& s,POINT screen) {
    for (int i=int(s.panels.size())-1;i>=0;--i)
        if (PtInRect(&s.panels[i].rect,screen))
            return i;
    return -1;
}

static int item_at(const State& s,const Panel& panel,POINT screen) {
    (void)s;
    for (const auto& row : panel.rows)
        if (screen.y>=row.rect.top && screen.y<row.rect.bottom)
            return row.index;
    return -1;
}

static void clear_other_hot(State& s,int keepPanel) {
    for (int i=0;i<int(s.panels.size());++i)
        if (i!=keepPanel)
            s.panels[i].hot = -1;
}

static void hover_menu(State& s,POINT screen) {
    int pi = panel_at(s,screen);
    if (pi<0)
        return;

    Panel& panel = s.panels[pi];
    int ii = item_at(s,panel,screen);
    bool changed = false;

    if (pi<int(s.panels.size())-1) {
        bool keepChild =
            ii>=0 &&
            s.panels[pi+1].parentItem==ii &&
            s.panels[pi+1].menu==
                s.data.menus[panel.menu].items[ii].submenu;

        if (!keepChild) {
            s.panels.resize(size_t(pi+1));
            update_window(s);
            changed = true;
        }
    }

    if (panel.hot!=ii) {
        panel.hot = ii;
        changed = true;
    }

    if (ii>=0 && !panel.rows.empty()) {
        const Item& item = s.data.menus[panel.menu].items[ii];
        if (selectable(item) && panel.selected!=ii) {
            panel.selected = ii;
            changed = true;
        }
    }

    clear_other_hot(s,pi);

    if (pi==int(s.panels.size())-1 && ii>=0) {
        const Item& item = s.data.menus[panel.menu].items[ii];
        if (selectable(item) && item.submenu>=0) {
            bool alreadyOpen =
                pi+1<int(s.panels.size()) &&
                s.panels[pi+1].parentItem==ii &&
                s.panels[pi+1].menu==item.submenu;
            if (!alreadyOpen) {
                open_submenu(s,pi,ii,false);
                changed = false;
            }
        }
    }

    if (changed)
        InvalidateRect(s.window,nullptr,FALSE);
}

static POINT local_to_screen(const State& s,LPARAM lp) {
    return {
        GET_X_LPARAM(lp)+s.x,
        GET_Y_LPARAM(lp)+s.y
    };
}

static void mouse_down(State& s,POINT screen) {
    int pi = panel_at(s,screen);
    if (pi<0)
        return;

    int ii = item_at(s,s.panels[pi],screen);
    if (ii<0)
        return;

    s.pressed = true;
    s.pressPanel = pi;
    s.pressItem = ii;
    SetCapture(s.window);
}

static void mouse_up(State& s,POINT screen) {
    if (!s.pressed)
        return;

    int pressPanel = s.pressPanel;
    int pressItem = s.pressItem;
    s.pressed = false;
    s.pressPanel = s.pressItem = -1;
    ReleaseCapture();

    int pi = panel_at(s,screen);
    if (pi<0 || pi!=pressPanel)
        return;

    int ii = item_at(s,s.panels[pi],screen);
    if (ii!=pressItem)
        return;

    const Item& item = s.data.menus[s.panels[pi].menu].items[ii];
    if (!selectable(item))
        return;

    if (item.submenu>=0)
        open_submenu(s,pi,ii,true);
    else
        finish(&s,item.id);
}

static void key_down(State& s,WPARAM key) {
    if (s.panels.empty())
        return;

    if (key==VK_ESCAPE) {
        if (s.panels.size()>1) {
            s.panels.pop_back();
            update_window(s);
        }
        else
            finish(&s,0);
        return;
    }

    if (key==VK_LEFT) {
        if (s.panels.size()>1) {
            s.panels.pop_back();
            update_window(s);
        }
        return;
    }

    Panel& deepest = s.panels.back();
    const auto& items = s.data.menus[deepest.menu].items;

    if (key==VK_RIGHT) {
        if (deepest.selected>=0 &&
            deepest.selected<int(items.size())) {
            const Item& item = items[deepest.selected];
            if (selectable(item) && item.submenu>=0) {
                int pi = int(s.panels.size())-1;
                open_submenu(s,pi,deepest.selected,true);
            }
        }
        return;
    }

    if (key==VK_RETURN || key==VK_SPACE) {
        if (deepest.selected>=0 &&
            deepest.selected<int(items.size())) {
            const Item& item = items[deepest.selected];
            if (!selectable(item))
                return;

            if (item.submenu>=0) {
                int pi = int(s.panels.size())-1;
                open_submenu(s,pi,deepest.selected,true);
            }
            else
                finish(&s,item.id);
        }
        return;
    }

    if (key==VK_UP || key==VK_DOWN ||
        key==VK_HOME || key==VK_END) {
        int count = int(items.size());
        if (!count)
            return;

        int target = -1;
        bool focus = GetFocus()==s.window;

        if (key==VK_HOME)
            target = first_selectable(s,deepest.menu);
        else if (key==VK_END)
            target = last_selectable(s,deepest.menu);
        else {
            int dir = key==VK_DOWN?1:-1;
            int start = deepest.selected;

            if (start<0 || start>=count)
                target = dir>0
                    ? first_selectable(s,deepest.menu)
                    : last_selectable(s,deepest.menu);
            else {
                int index = start;
                for (int step=0;step<count;++step) {
                    index = (index+dir+count)%count;
                    if (selectable(items[index])) {
                        target = index;
                        break;
                    }
                }
            }
        }

        if (target>=0) {
            deepest.selected = target;
            deepest.hot = -1;
            clear_other_hot(s,int(s.panels.size())-1);
            ensure_visible(s,deepest,target);
            InvalidateRect(s.window,nullptr,FALSE);
        }

        (void)focus;
    }
}

static void box(
    HDC dc,RECT rect,
    COLORREF background,COLORREF outline,
    int ellipse
) {
    HBRUSH brush = CreateSolidBrush(background);
    HPEN pen = CreatePen(PS_SOLID,1,outline);
    if (!brush || !pen) {
        if (brush) DeleteObject(brush);
        if (pen) DeleteObject(pen);
        return;
    }

    HGDIOBJ oldBrush = SelectObject(dc,brush);
    HGDIOBJ oldPen = SelectObject(dc,pen);
    RoundRect(
        dc,rect.left,rect.top,rect.right,rect.bottom,
        ellipse,ellipse
    );
    SelectObject(dc,oldBrush);
    SelectObject(dc,oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}

static void draw_label(
    HDC dc,RECT rect,
    const std::wstring& value,
    HFONT font,COLORREF color,UINT flags
) {
    HGDIOBJ old = SelectObject(dc,usable(font));
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,color);
    DrawTextW(
        dc,value.c_str(),-1,&rect,
        flags|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX
    );
    SelectObject(dc,old);
}

static void fill_color(HDC dc,RECT rect,COLORREF color) {
    SetDCBrushColor(dc,color);
    FillRect(dc,&rect,HBRUSH(GetStockObject(DC_BRUSH)));
}

static void paint(State& s,HWND w) {
    PAINTSTRUCT ps{};
    HDC target = BeginPaint(w,&ps);
    if (!target) {
        EndPaint(w,&ps);
        return;
    }

    RECT client{};
    GetClientRect(w,&client);
    int width = client.right-client.left;
    int height = client.bottom-client.top;

    if (width<=0 || height<=0) {
        EndPaint(w,&ps);
        return;
    }

    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target,width,height);
    if (!dc || !bitmap) {
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        EndPaint(w,&ps);
        return;
    }

    HGDIOBJ oldBitmap = SelectObject(dc,bitmap);
    fill_color(dc,client,s.colors.panel);

    int padX = S(s,8);
    int padY = S(s,7);
    int labelLeft = S(s,40);
    int rightPad = S(s,15);
    int rowHeight = S(s,34);
    int panelEllipse = S(s,22);
    int itemEllipse = S(s,14);
    int arrowSize = S(s,14);

    for (int pi=0;pi<int(s.panels.size());++pi) {
        const Panel& panel = s.panels[pi];
        RECT panelClient{
            int(panel.rect.left)-s.x,
            int(panel.rect.top)-s.y,
            int(panel.rect.right)-s.x,
            int(panel.rect.bottom)-s.y
        };

        box(
            dc,panelClient,
            s.colors.panel,s.colors.border,panelEllipse
        );

        const auto& items = s.data.menus[panel.menu].items;

        for (const auto& row : panel.rows) {
            if (row.index<0 || row.index>=int(items.size()))
                continue;

            const Item& item = items[row.index];
            RECT rect{
                int(row.rect.left)-s.x,
                int(row.rect.top)-s.y,
                int(row.rect.right)-s.x,
                int(row.rect.bottom)-s.y
            };

            if (item.separator) {
                int middle = (rect.top+rect.bottom)/2;
                RECT line{
                    rect.left+S(s,14),
                    middle,
                    rect.right-S(s,14),
                    middle+std::max(1,S(s,1))
                };
                fill_color(dc,line,s.colors.border);
                continue;
            }

            bool active =
                row.index==panel.hot ||
                (pi==int(s.panels.size())-1 &&
                    row.index==panel.selected) ||
                (pi+1<int(s.panels.size()) &&
                    row.index==s.panels[pi+1].parentItem);

            if (active && !item.disabled) {
                RECT highlight{
                    rect.left+padX,
                    rect.top+S(s,2),
                    rect.right-padX,
                    rect.bottom-S(s,2)
                };
                box(
                    dc,highlight,
                    s.colors.hover,s.colors.hover,itemEllipse
                );
            }

            COLORREF textColor =
                item.disabled?s.colors.muted:s.colors.text;

            int textRight = rect.right-rightPad;

            if (item.submenu>=0) {
                int arrowX = textRight-arrowSize;
                int arrowY = rect.top+(rowHeight-arrowSize)/2;
                svg_draw(
                    dc,SVG_FORWARD,
                    arrowX,arrowY,arrowSize,
                    active && !item.disabled
                        ?s.colors.accent
                        :s.colors.muted
                );
                textRight -= arrowSize+S(s,16);
            }

            if (!item.shortcut.empty()) {
                int shortcutWidth =
                    measure_text(dc,s.shortcutFont,item.shortcut).cx;
                RECT shortcutRect{
                    textRight-shortcutWidth,
                    rect.top,
                    textRight,
                    rect.bottom
                };
                draw_label(
                    dc,shortcutRect,item.shortcut,
                    s.shortcutFont,s.colors.muted,
                    DT_RIGHT|DT_END_ELLIPSIS
                );
                textRight -= shortcutWidth+S(s,28);
            }

            if (item.checked) {
                int size = S(s,16);
                svg_draw(
                    dc,SVG_CHECK,
                    rect.left+S(s,15),
                    rect.top+(rowHeight-size)/2,
                    size,
                    item.disabled?s.colors.muted:s.colors.accent
                );
            }

            int labelX = int(rect.left)+labelLeft;
            RECT labelRect{
                labelX,
                rect.top,
                std::max(labelX,textRight),
                rect.bottom
            };
            draw_label(
                dc,labelRect,item.label,
                s.labelFont,textColor,
                DT_LEFT|DT_END_ELLIPSIS
            );
        }

        if (panel.maxScroll>0 && panel.height>0) {
            const auto& heights = s.metrics[panel.menu].heights;
            int totalHeight = 0;
            for (int value : heights)
                totalHeight += value;

            int padTop = padY;
            int contentHeight = panel.height-padTop*2;
            int track = std::max(1,contentHeight);
            int thumb = std::clamp(
                MulDiv(track,contentHeight,std::max(contentHeight,totalHeight)),
                S(s,24),track
            );
            int travel = std::max(0,track-thumb);
            int offset = panel.maxScroll>0
                ? MulDiv(panel.scroll,travel,panel.maxScroll)
                : 0;
            int thumbWidth = S(s,4);
            RECT thumbRect{
                panelClient.right-S(s,7),
                panelClient.top+padTop+offset,
                panelClient.right-S(s,7)+thumbWidth,
                panelClient.top+padTop+offset+thumb
            };
            box(
                dc,thumbRect,
                s.colors.border,s.colors.border,S(s,4)
            );
        }
    }

    BitBlt(target,0,0,width,height,dc,0,0,SRCCOPY);

    SelectObject(dc,oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
    EndPaint(w,&ps);
}

static LRESULT CALLBACK proc(
    HWND w,UINT msg,WPARAM wp,LPARAM lp
) {
    State *s = reinterpret_cast<State*>(
        GetWindowLongPtrW(w,GWLP_USERDATA)
    );

    if (msg==WM_NCCREATE) {
        auto *create = reinterpret_cast<CREATESTRUCTW*>(lp);
        s = static_cast<State*>(create->lpCreateParams);
        if (s) {
            s->window = w;
            SetWindowLongPtrW(w,GWLP_USERDATA,(LONG_PTR)s);
        }
    }

    if (!s)
        return DefWindowProcW(w,msg,wp,lp);

    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        paint(*s,w);
        return 0;

    case WM_MOUSEMOVE: {
        POINT screen = local_to_screen(*s,lp);
        hover_menu(*s,screen);
        TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,w,0};
        TrackMouseEvent(&tracking);
        return 0;
    }

    case WM_MOUSELEAVE: {
        for (auto& panel : s->panels)
            panel.hot = -1;
        InvalidateRect(w,nullptr,FALSE);
        return 0;
    }

    case WM_LBUTTONDOWN: {
        POINT screen = local_to_screen(*s,lp);
        mouse_down(*s,screen);
        return 0;
    }

    case WM_LBUTTONUP: {
        POINT screen = local_to_screen(*s,lp);
        mouse_up(*s,screen);
        return 0;
    }

    case WM_CAPTURECHANGED:
        s->pressed = false;
        s->pressPanel = s->pressItem = -1;
        return 0;

    case WM_MOUSEWHEEL: {
        POINT screen{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        int pi = panel_at(*s,screen);
        if (pi<0)
            pi = int(s->panels.size())-1;
        if (pi<0)
            return 0;

        int steps = GET_WHEEL_DELTA_WPARAM(wp)/WHEEL_DELTA;
        if (!steps)
            steps = GET_WHEEL_DELTA_WPARAM(wp)>0?1:-1;

        Panel& panel = s->panels[pi];
        int next = std::clamp(panel.scroll-steps,0,panel.maxScroll);
        if (next!=panel.scroll) {
            panel.scroll = next;
            panel.hot = -1;
            update_rows(*s,panel);
            InvalidateRect(w,nullptr,FALSE);
        }
        return 0;
    }

    case WM_KEYDOWN:
        key_down(*s,wp);
        return 0;

    case WM_ACTIVATE:
        if (LOWORD(wp)==WA_INACTIVE && !s->finished)
            PostMessageW(w,WM_CLOSE,0,0);
        return 0;

    case WM_CLOSE:
        finish(s,0);
        return 0;

    case WM_DESTROY:
        if (s->window==w)
            s->window = nullptr;
        s->finished = true;
        return 0;

    case WM_NCDESTROY:
        SetWindowLongPtrW(w,GWLP_USERDATA,0);
        return DefWindowProcW(w,msg,wp,lp);
    }

    return DefWindowProcW(w,msg,wp,lp);
}

static bool register_class() {
    static ATOM atom = 0;
    if (atom)
        return true;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"SearchWV.Menu";
    wc.lpfnWndProc = proc;
    wc.hCursor = LoadCursorW(nullptr,IDC_ARROW);
    wc.style = CS_DROPSHADOW;

    atom = RegisterClassExW(&wc);
    return atom!=0 || GetLastError()==ERROR_CLASS_ALREADY_EXISTS;
}

} // namespace swvm

extern "C" UINT swv_menu_pick(HMENU menu,HWND owner,POINT point) {
    using namespace swvm;

    if (!menu || !IsWindow(owner) || !register_class())
        return 0;

    State state;
    state.owner = owner;

    int root = parse_menu(menu,state.data);
    if (state.data.menus.empty() ||
        state.data.menus[size_t(root)].items.empty())
        return 0;

    UINT dpi = GetDpiForWindow(owner);
    state.dpi = dpi?int(dpi):96;
    state.colors = palette();
    state.labelFont = make_font(state.dpi,14,400);
    state.shortcutFont = make_font(state.dpi,12,400);
    compute_metrics(state);

    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoW(
        MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),
        &monitor
    );
    state.work = monitor.rcWork;

    const Metrics& rootMetrics = state.metrics[0];
    int padY = S(state,7);
    int maxHeight = std::max(
        S(state,96),int(state.work.bottom-state.work.top)-S(state,16)
    );

    Panel rootPanel;
    rootPanel.menu = root;
    rootPanel.height = std::min(rootMetrics.height,maxHeight);

    int width = rootMetrics.width;
    int height = rootPanel.height;
    int x = point.x;
    int y = point.y;

    if (x+width>int(state.work.right))
        x = int(state.work.right)-width;
    x = std::max(int(state.work.left),x);

    if (y+height>int(state.work.bottom))
        y = int(state.work.bottom)-height;
    y = std::max(int(state.work.top),y);

    rootPanel.rect = {x,y,x+width,y+height};
    update_rows(state,rootPanel);
    state.panels.push_back(std::move(rootPanel));

    HWND window = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        L"SearchWV.Menu",
        L"Search WV",
        WS_POPUP,
        x,y,width,height,
        owner,nullptr,
        GetModuleHandleW(nullptr),
        &state
    );

    if (!window)
        return 0;

    update_window(state);

    ShowWindow(window,SW_SHOW);
    SetActiveWindow(window);
    SetFocus(window);
    UpdateWindow(window);

    MSG message{};
    while (!state.finished) {
        BOOL result = GetMessageW(&message,nullptr,0,0);
        if (result<=0) {
            if (!result)
                PostQuitMessage(int(message.wParam));
            break;
        }

        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    if (IsWindow(window))
        DestroyWindow(window);

    return state.result;
}
