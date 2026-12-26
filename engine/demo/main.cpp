// SearchWV Engine Demo: a minimal Win32 window hosting the engine.
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "swv_engine/engine.h"

namespace {

constexpr UINT WM_APP_TITLE = WM_APP + 1;
constexpr UINT WM_APP_LOADED = WM_APP + 2;
constexpr UINT WM_APP_INVALIDATE = WM_APP + 3;

struct DemoState {
    SwvEngine* engine = nullptr;
    HWND hwnd = nullptr;
    std::string url;
    float scroll_y = 0.f;
    int width = 0;
    int height = 0;
    FILE* log_file = nullptr;

    // Navigation runs on a dedicated worker thread so the window keeps pumping
    // messages (and showing a loading screen) while pages fetch and run scripts.
    std::thread worker;
    std::mutex mutex;
    std::condition_variable cv;
    std::string request_url;
    std::string pending_title;
    bool has_request = false;
    bool quit = false;
    std::atomic<bool> loading{false};
    std::atomic<bool> worker_busy{false};
    std::chrono::steady_clock::time_point nav_start{};
    unsigned loading_ticks = 0;

    bool console_open = false;
    int console_height = 220;
    HWND console_output = nullptr;
    HWND console_input = nullptr;
    std::vector<std::string> console_lines;
};

void start_navigation(DemoState* st, const std::string& url) {
    if (!st || !st->engine || st->worker_busy.load()) return;
    st->url = url;
    st->loading = true;
    st->loading_ticks = 0;
    st->nav_start = std::chrono::steady_clock::now();
    st->worker_busy.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lk(st->mutex);
        st->request_url = url;
        st->has_request = true;
    }
    st->cv.notify_one();
    SetWindowTextW(st->hwnd, L"SearchWV Engine Demo (Loading...)");
    SetTimer(st->hwnd, 1, 100, nullptr);
    InvalidateRect(st->hwnd, nullptr, FALSE);
}

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring out((size_t)n, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
    return out;
}

std::string wide_to_utf8(const wchar_t* s) {
    if (!s || !*s) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return std::string();
    std::string out((size_t)(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s, -1, out.data(), n - 1, nullptr, nullptr);
    return out;
}

void demo_log(void* user, const char* level, const char* message) {
    auto* st = static_cast<DemoState*>(user);
    if (!st) return;
    std::string line = std::string("[") + (level ? level : "log") + "] " + (message ? message : "");
    OutputDebugStringW((utf8_to_wide(line) + L"\n").c_str());
    std::lock_guard<std::mutex> lk(st->mutex);
    if (st->log_file) {
        std::fprintf(st->log_file, "%s\n", line.c_str());
        std::fflush(st->log_file);
    }
    {
        std::lock_guard<std::mutex> lk(st->mutex);
        st->console_lines.push_back(line);
        if (st->console_lines.size() > 1000) st->console_lines.erase(st->console_lines.begin());
    }
    if (st->console_output) {
        std::wstring wline = utf8_to_wide(line);
        int len = GetWindowTextLengthW(st->console_output);
        SendMessageW(st->console_output, EM_SETSEL, (WPARAM)len, (LPARAM)len);
        SendMessageW(st->console_output, EM_REPLACESEL, FALSE, (LPARAM)(wline + L"\r\n").c_str());
    }
}

// Callbacks may arrive on the navigation worker thread; hand them to the UI
// thread instead of touching windows directly from the worker.
void demo_title(void* user, const char* title) {
    auto* st = static_cast<DemoState*>(user);
    if (!st) return;
    {
        std::lock_guard<std::mutex> lk(st->mutex);
        st->pending_title = title ? title : "";
        if (st->log_file && title && *title) {
            std::fprintf(st->log_file, "[title] %s\n", title);
            std::fflush(st->log_file);
        }
    }
    if (st->hwnd) PostMessageW(st->hwnd, WM_APP_TITLE, 0, 0);
}

void demo_invalidate(void* user) {
    auto* st = static_cast<DemoState*>(user);
    if (!st) return;
    if (st->hwnd) PostMessageW(st->hwnd, WM_APP_INVALIDATE, 0, 0);
}

void paint_loading_screen(HWND hwnd, HDC hdc, DemoState* st) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    HBRUSH bg = CreateSolidBrush(RGB(15, 23, 42));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    SetBkMode(hdc, TRANSPARENT);
    int pad = 36;
    RECT text_rc{rc.left + pad, rc.top + pad, rc.right - pad, rc.bottom - pad};

    HFONT title_font = CreateFontW(-30, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                   OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                   DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HFONT body_font = CreateFontW(-17, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                  DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HFONT url_font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 DEFAULT_PITCH | FF_DONTCARE, L"Consolas");

    HGDIOBJ old_font = SelectObject(hdc, title_font);
    SetTextColor(hdc, RGB(248, 250, 252));
    const wchar_t* dots[] = {L"", L".", L"..", L"..."};
    std::wstring heading = L"Loading" + std::wstring(dots[(st ? st->loading_ticks : 0) % 4]);
    RECT line = text_rc;
    DrawTextW(hdc, heading.c_str(), -1, &line, DT_LEFT | DT_TOP | DT_SINGLELINE);
    text_rc.top += 46;

    if (st) {
        double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - st->nav_start).count();
        wchar_t elapsed[64];
        swprintf(elapsed, 64, L"%.1f s", secs);
        SelectObject(hdc, body_font);
        SetTextColor(hdc, RGB(148, 163, 184));
        std::wstring sub = L"Fetching the document, stylesheets and scripts, then running page JavaScript.";
        RECT sub_rc = text_rc;
        DrawTextW(hdc, sub.c_str(), -1, &sub_rc, DT_LEFT | DT_TOP | DT_WORDBREAK);
        text_rc.top += 54;
        std::wstring status = std::wstring(L"Elapsed: ") + elapsed + L"   (this window stays responsive; close it to cancel)";
        RECT st_rc = text_rc;
        DrawTextW(hdc, status.c_str(), -1, &st_rc, DT_LEFT | DT_TOP | DT_SINGLELINE);
        text_rc.top += 40;

        std::wstring shown_url = utf8_to_wide(st->url);
        if (shown_url.rfind(L"data:", 0) == 0) shown_url = L"(built-in demo page)";
        if (shown_url.size() > 110) shown_url = shown_url.substr(0, 107) + L"...";
        SelectObject(hdc, url_font);
        SetTextColor(hdc, RGB(125, 211, 252));
        RECT url_rc = text_rc;
        DrawTextW(hdc, shown_url.c_str(), -1, &url_rc, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_EDITCONTROL);
    }

    SelectObject(hdc, old_font);
    DeleteObject(title_font);
    DeleteObject(body_font);
    DeleteObject(url_font);
}

std::string url_encode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back((char)c);
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        }
    }
    return out;
}

const char* kBuiltinPage = R"HTML(<!DOCTYPE html>
<html>
<head>
<title>Engine Demo</title>
<style>
  body { margin: 24px; font-family: sans-serif; font-size: 15px; color: #1f2937; background: #f8fafc; }
  h1 { font-size: 28px; color: #0f172a; margin: 0 0 8px 0; }
  h2 { font-size: 19px; color: #1d4ed8; margin: 22px 0 8px 0; }
  p { margin: 0 0 10px 0; line-height: 1.5; }
  .card { background: #ffffff; border: 1px solid #cbd5e1; border-radius: 10px; padding: 14px 16px; margin: 10px 0; }
  .pill { display: inline-block; background: #dbeafe; color: #1e40af; border-radius: 12px; padding: 3px 10px; margin-right: 6px; font-size: 13px; }
  .muted { color: #64748b; font-size: 13px; }
  .btn { display: inline-block; background: #2563eb; color: #ffffff; border-radius: 6px; padding: 7px 14px; margin-top: 6px; }
  .btn:hover { background: #1d4ed8; }
  a { color: #2563eb; text-decoration: underline; }
  code { font-family: monospace; background: #e2e8f0; padding: 1px 4px; border-radius: 3px; }
  .row { margin: 6px 0; }
  .box { display: inline-block; width: 54px; height: 34px; margin-right: 8px; border-radius: 6px; }
</style>
</head>
<body>
  <h1 id="heading">SearchWV Engine</h1>
  <p class="muted">HTML &rarr; DOM &rarr; CSS cascade &rarr; layout &rarr; GDI paint, with SpiderMonkey for JavaScript.</p>

  <div class="card">
    <h2>DOM script output</h2>
    <p id="status" class="row">Waiting for script&hellip;</p>
    <span class="pill" id="p1">inline-block</span>
    <span class="pill">border-radius</span>
    <span class="pill">text wrapping</span>
  </div>

  <div class="card" id="list-card">
    <h2>Dynamically created list</h2>
    <ul id="list"><li>static item</li></ul>
    <div class="btn" id="btn">Click me</div>
  </div>

  <div class="card">
    <h2>Colours &amp; boxes</h2>
    <div class="row">
      <span class="box" style="background:#ef4444"></span>
      <span class="box" style="background:#f59e0b"></span>
      <span class="box" style="background:#10b981"></span>
      <span class="box" style="background:#3b82f6"></span>
      <span class="box" style="background:#8b5cf6"></span>
    </div>
    <p style="text-align:center">Centered text</p>
    <p style="text-align:right">Right-aligned text</p>
    <p><b>Bold</b>, <i>italic</i>, <u>underlined</u>, <s>struck</s>, and <code>monospace code</code>.</p>
  </div>

  <div class="card">
    <h2>Form controls</h2>
    <p><input type="text" value="editable value"> <input type="checkbox" checked> <input type="checkbox"></p>
    <p><select><option>First option</option><option selected>Second option</option></select></p>
    <p><a href="https://example.com/">An example link</a></p>
  </div>

  <p class="muted" id="tail">Scroll with the mouse wheel or arrow keys. Press F5 to reload.</p>

  <script>
    console.log('page script started, title=' + document.title);
    var status = document.getElementById('status');
    status.textContent = 'Script ran: ' + document.querySelectorAll('.pill').length + ' pills, ' + document.getElementsByTagName('div').length + ' divs';
    status.style.color = '#047857';
    status.style.fontWeight = '700';
    var list = document.getElementById('list');
    for (var i = 1; i <= 3; i++) {
      var li = document.createElement('li');
      li.textContent = 'Generated item ' + i;
      list.appendChild(li);
    }
    var btn = document.getElementById('btn');
    var clicks = 0;
    btn.addEventListener('click', function () {
      clicks++;
      btn.textContent = 'Clicked ' + clicks + ' time' + (clicks === 1 ? '' : 's');
      console.log('button clicked ' + clicks);
    });
    document.getElementById('heading').addEventListener('click', function () {
      console.log('heading clicked');
      document.getElementById('heading').classList.toggle('active');
    });
    setTimeout(function () {
      console.log('timer fired; heading fontSize=' + getComputedStyle(document.getElementById('heading')).fontSize);
    }, 0);
    console.log('script finished, window=' + window.innerWidth + 'x' + window.innerHeight);
  </script>
</body>
</html>
)HTML";

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<DemoState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            auto* st = reinterpret_cast<DemoState*>(cs->lpCreateParams);
            if (st) {
                st->console_output = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                    WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
                    0, 0, 0, 0, hwnd, nullptr, cs->hInstance, nullptr);
                st->console_input = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"> ",
                    WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                    0, 0, 0, 0, hwnd, nullptr, cs->hInstance, nullptr);
                ShowWindow(st->console_output, SW_HIDE);
                ShowWindow(st->console_input, SW_HIDE);
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE: {
            if (!st) break;
            int w = LOWORD(lp), h = HIWORD(lp);
            st->width = w;
            st->height = st->console_open ? std::max(0, h - st->console_height) : h;
            if (st->console_output && st->console_input) {
                int input_h = 28;
                if (st->console_open) {
                    MoveWindow(st->console_output, 0, h - st->console_height, w, st->console_height - input_h, TRUE);
                    MoveWindow(st->console_input, 0, h - input_h, w, input_h, TRUE);
                } else {
                    MoveWindow(st->console_output, 0, h, 0, 0, TRUE);
                    MoveWindow(st->console_input, 0, h, 0, 0, TRUE);
                }
            }
            if (w > 0 && h > 0 && st->engine && !st->loading.load()) {
                swv_engine_set_viewport(st->engine, w, st->height);
                float max_scroll = std::max(0.f, swv_engine_content_height(st->engine) - (float)st->height);
                if (st->scroll_y > max_scroll) st->scroll_y = max_scroll;
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            // Never touch the engine from the UI thread while a navigation is in flight.
            if (st && st->engine && !st->loading.load() && st->width > 0 && st->height > 0) {
                st->worker_busy.load(std::memory_order_acquire);
                HDC mem = CreateCompatibleDC(hdc);
                HBITMAP bmp = CreateCompatibleBitmap(hdc, st->width, st->height);
                HGDIOBJ old = SelectObject(mem, bmp);
                swv_engine_paint(st->engine, mem, st->width, st->height, st->scroll_y);
                BitBlt(hdc, 0, 0, st->width, st->height, mem, 0, 0, SRCCOPY);
                SelectObject(mem, old);
                DeleteObject(bmp);
                DeleteDC(mem);
            } else {
                paint_loading_screen(hwnd, hdc, st);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_TIMER: {
            if (st && st->loading.load()) {
                st->loading_ticks++;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_APP_TITLE: {
            if (st) {
                std::string title;
                {
                    std::lock_guard<std::mutex> lk(st->mutex);
                    title = st->pending_title;
                }
                std::string text = title.empty() ? "SearchWV Engine Demo" : title + " - SearchWV Engine Demo";
                SetWindowTextW(hwnd, utf8_to_wide(text).c_str());
            }
            return 0;
        }
        case WM_APP_INVALIDATE: {
            if (st && !st->loading.load()) InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_LOADED: {
            if (!st) break;
            st->worker_busy.load(std::memory_order_acquire);
            KillTimer(hwnd, 1);
            st->loading = false;
            if (st->engine) {
                std::string final_url = swv_engine_url(st->engine);
                if (!final_url.empty()) st->url = final_url;
                swv_engine_set_viewport(st->engine, st->width, st->height);
                st->scroll_y = 0.f;
                std::string title = swv_engine_title(st->engine);
                std::string text = title.empty() ? "SearchWV Engine Demo" : title + " - SearchWV Engine Demo";
                if (wp == 0 && !swv_engine_last_error(st->engine)[0]) text = "SearchWV Engine Demo";
                SetWindowTextW(hwnd, utf8_to_wide(text).c_str());
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (!st || !st->engine || st->loading.load()) break;
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            st->scroll_y -= (float)delta / (float)WHEEL_DELTA * 64.f;
            float max_scroll = std::max(0.f, swv_engine_content_height(st->engine) - (float)st->height);
            st->scroll_y = std::max(0.f, std::min(st->scroll_y, max_scroll));
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_COMMAND: {
            if (!st || !st->console_input) break;
            if ((HWND)lp == st->console_input && HIWORD(wp) == 0) {
                wchar_t buf[4096]{};
                GetWindowTextW(st->console_input, buf, 4096);
                std::wstring w(buf);
                if (w.rfind(L"> ", 0) == 0) w.erase(0, 2);
                std::string code = wide_to_utf8(w.c_str());
                if (!code.empty()) {
                    char* err = nullptr;
                    bool ok = swv_engine_eval(st->engine, code.c_str(), "console", &err);
                    std::string line = std::string("> ") + code;
                    demo_log(st, "command", line.c_str());
                    if (!ok) demo_log(st, "error", err ? err : "JavaScript error");
                    swv_engine_free(err);
                    SetWindowTextW(st->console_input, L"> ");
                    SendMessageW(st->console_input, EM_SETSEL, 2, 2);
                }
            }
            break;
        }
        case WM_KEYDOWN: {
            if (!st || !st->engine) break;
            if (hwnd == GetFocus() && wp == VK_F12) {
                st->console_open = !st->console_open;
                ShowWindow(st->console_output, st->console_open ? SW_SHOW : SW_HIDE);
                ShowWindow(st->console_input, st->console_open ? SW_SHOW : SW_HIDE);
                if (st->console_open) {
                    SetWindowTextW(st->console_input, L"> ");
                    SetFocus(st->console_input);
                    SendMessageW(st->console_input, EM_SETSEL, 2, 2);
                }
                RECT client{}; GetClientRect(hwnd, &client);
                st->height = st->console_open ? std::max(0, (int)(client.bottom - client.top) - st->console_height)
                                                : client.bottom - client.top;
                swv_engine_set_viewport(st->engine, client.right - client.left, st->height);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (GetFocus() == st->console_input) {
                if (wp == VK_RETURN) {
                    wchar_t buf[4096]{};
                    GetWindowTextW(st->console_input, buf, 4096);
                    std::wstring w(buf);
                    if (w.rfind(L"> ", 0) == 0) w.erase(0, 2);
                    std::string code = wide_to_utf8(w.c_str());
                    if (!code.empty()) {
                        char* err = nullptr;
                        bool ok = swv_engine_eval(st->engine, code.c_str(), "console", &err);
                        demo_log(st, "command", (std::string("> ") + code).c_str());
                        if (!ok) demo_log(st, "error", err ? err : "JavaScript error");
                        swv_engine_free(err);
                        SetWindowTextW(st->console_input, L"> ");
                        SendMessageW(st->console_input, EM_SETSEL, 2, 2);
                    }
                    return 0;
                }
                break;
            }
            if (wp == VK_F12) {
                st->console_open = !st->console_open;
                if (st->console_output) {
                    ShowWindow(st->console_output, st->console_open ? SW_SHOW : SW_HIDE);
                    ShowWindow(st->console_input, st->console_open ? SW_SHOW : SW_HIDE);
                }
                RECT client{}; GetClientRect(hwnd, &client);
                st->height = st->console_open ? std::max(0, (int)(client.bottom - client.top) - st->console_height)
                                                : client.bottom - client.top;
                swv_engine_set_viewport(st->engine, client.right - client.left, st->height);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_F5) {
                if (!st->loading.load()) start_navigation(st, st->url);
                return 0;
            }
            if (st->loading.load()) break;
            bool handled = true;
            switch (wp) {
                case VK_DOWN: st->scroll_y += 48.f; break;
                case VK_UP: st->scroll_y -= 48.f; break;
                case VK_NEXT: st->scroll_y += (float)st->height * 0.85f; break;
                case VK_PRIOR: st->scroll_y -= (float)st->height * 0.85f; break;
                case VK_HOME: st->scroll_y = 0.f; break;
                case VK_END: st->scroll_y = swv_engine_content_height(st->engine); break;
                default: handled = false; break;
            }
            if (handled) {
                float max_scroll = std::max(0.f, swv_engine_content_height(st->engine) - (float)st->height);
                st->scroll_y = std::max(0.f, std::min(st->scroll_y, max_scroll));
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            if (handled) return 0;
            break;
        }
        case WM_CLOSE: {
            // A JavaScript runaway on the worker thread cannot be joined; end the
            // demo process directly instead of deadlocking on shutdown.
            if (st && st->worker_busy.load()) {
                std::lock_guard<std::mutex> lk(st->mutex);
                if (st->log_file) std::fflush(st->log_file);
                ExitProcess(0);
            }
            break;
        }
        case WM_LBUTTONDOWN: {
            if (!st || st->loading.load() || !st->engine) break;
            POINT p{LOWORD(lp), HIWORD(lp)};
            char* href = nullptr;
            int hit = swv_engine_click(st->engine, (float)p.x, st->scroll_y + (float)p.y, &href);
            if (hit && href && href[0]) {
                start_navigation(st, href);
            } else if (hit) {
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            if (href) swv_engine_free(href);
            return 0;
        }
        case WM_DESTROY: {
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

std::string initial_url() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::string url;
    if (argv && argc > 1) {
        url = wide_to_utf8(argv[1]);
    }
    if (argv) LocalFree(argv);
    if (url.empty()) {
        url = "data:text/html;charset=utf-8," + url_encode(kBuiltinPage);
    }
    return url;
}

} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    SetProcessDPIAware();

    DemoState state;
    state.log_file = _wfopen(L"swv-demo-log.txt", L"w");

    WNDCLASSW wc{};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"SwvEngineDemoWindow";
    RegisterClassW(&wc);

    RECT rc{0, 0, 1100, 860};
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"SearchWV Engine Demo", WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top,
                                nullptr, nullptr, inst, &state);
    if (!hwnd) return 1;

    SwvEngineCallbacks cb{};
    cb.user = &state;
    cb.on_log = demo_log;
    cb.on_title = demo_title;
    cb.on_invalidate = demo_invalidate;
    state.engine = swv_engine_create(cb);
    if (!state.engine) {
        MessageBoxW(hwnd, L"Failed to create the engine.", L"SearchWV Engine Demo", MB_ICONERROR);
        return 1;
    }

    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    RECT client{};
    GetClientRect(hwnd, &client);
    state.width = client.right - client.left;
    state.height = client.bottom - client.top;
    state.hwnd = hwnd;
    swv_engine_set_viewport(state.engine, state.width, state.height);

    // Persistent navigation worker: keeps SpiderMonkey and navigation on one
    // thread while the UI thread stays free to paint the loading screen.
    state.worker = std::thread([&state]() {
        for (;;) {
            std::string url;
            {
                std::unique_lock<std::mutex> lk(state.mutex);
                state.cv.wait(lk, [&state] { return state.quit || state.has_request; });
                if (state.quit) return;
                url = state.request_url;
                state.has_request = false;
            }
            bool ok = state.engine && swv_engine_navigate(state.engine, url.c_str());
            state.worker_busy.store(false, std::memory_order_release);
            PostMessageW(state.hwnd, WM_APP_LOADED, ok ? 1 : 0, 0);
        }
    });

    state.url = initial_url();
    start_navigation(&state, state.url);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    {
        std::lock_guard<std::mutex> lk(state.mutex);
        state.quit = true;
        state.has_request = false;
    }
    state.cv.notify_all();
    if (state.worker.joinable()) state.worker.join();
    swv_engine_destroy(state.engine);
    if (state.log_file) std::fclose(state.log_file);
    return 0;
}
