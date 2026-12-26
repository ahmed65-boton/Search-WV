#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl.h>
#include <WebView2.h>
#include <winhttp.h>
#include <bcrypt.h>

#include <string>
#include <vector>
#include <memory>
#include <mutex>
#include <deque>
#include <thread>
#include <algorithm>

using std::min;
using std::max;

#include <gdiplus.h>
#include "swv_downloads.hpp"

extern "C" BOOL swv_private(void);

#pragma comment(lib,"gdiplus.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"winhttp.lib")
#pragma comment(lib,"bcrypt.lib")

namespace swvd {

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Callback;

using Operation =
    ComPtr<ICoreWebView2DownloadOperation>;

struct Entry {
    Operation op;

    bool aria2 = false;
    std::wstring uri;
    std::wstring cookie;
    std::wstring path;
    std::wstring dir;
    std::wstring name;

    std::wstring gid;
    int ariaStatus = 0;
    INT64 ariaReceived = 0;
    INT64 ariaTotal = -1;
    std::wstring ariaError;
};

using EntryPtr = std::shared_ptr<Entry>;

static std::mutex sync;
static std::vector<EntryPtr> downloads;

static HWND popup = nullptr;
static HWND browser = nullptr;
static HWND searchBox = nullptr;
static wchar_t searchQuery[256] = {};
static int downloadFilter = 0; // 0=all, 1=active, 2=completed
static RECT filterRect[3]{};
static RECT clearCompletedRect{}, clearAllRect{};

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
    EntryPtr entry;
};

static std::vector<Button> buttons;
static EntryPtr pressed;
static int pressedAction = -1;

static void notify_panel();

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

static std::wstring path_of(ICoreWebView2DownloadOperation* op);

static bool text_matches(const std::wstring& text,const wchar_t* query) {
    if(!query||!*query)return true;
    std::wstring a=text,b=query;
    for(auto& c:a)c=(wchar_t)towlower(c);
    for(auto& c:b)c=(wchar_t)towlower(c);
    return a.find(b)!=std::wstring::npos;
}

static bool download_matches(const EntryPtr& entry) {
    if(!entry)return false;

    bool running=false,done=false;
    std::wstring text=entry->uri;

    if(entry->aria2) {
        text+=L" "+entry->path;
        running=entry->ariaStatus<=3;
        done=entry->ariaStatus==4;
    }
    else if(entry->op) {
        text+=L" "+path_of(entry->op.Get());
        COREWEBVIEW2_DOWNLOAD_STATE state{};
        if(SUCCEEDED(entry->op->get_State(&state))) {
            running=state==COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS;
            done=state==COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED;
        }
    }

    if(downloadFilter==1&&!running)return false;
    if(downloadFilter==2&&!done)return false;
    return text_matches(text,searchQuery);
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

// --- aria2 download service (JSON-RPC over localhost) ---

enum AriaCommandKind {
    ARIA_ADD,
    ARIA_PAUSE,
    ARIA_RESUME,
    ARIA_STOP,
    ARIA_LIMIT
};

static int speedLimitIndex=-1;
static const DWORD speedLimits[4]={0,1024u*1024u,5u*1024u*1024u,10u*1024u*1024u};
static const wchar_t *speedNames[4]={L"Unlimited",L"1 MB/s",L"5 MB/s",L"10 MB/s"};
static RECT speedRect{};

static int speed_index() {
    if (speedLimitIndex<0) {
        DWORD value=0,bytes=sizeof(value);
        if (RegGetValueW(HKEY_CURRENT_USER,L"Software\\Search WV",
                L"DownloadLimitIndex",RRF_RT_REG_DWORD,nullptr,&value,&bytes)==ERROR_SUCCESS &&
            value<4)
            speedLimitIndex=int(value);
        else
            speedLimitIndex=0;
    }
    return speedLimitIndex;
}

struct AriaCommand {
    AriaCommandKind kind;
    EntryPtr entry;
};

static std::deque<AriaCommand> ariaCommands;
static HANDLE ariaWake = nullptr;
static HANDLE ariaThread = nullptr;
static volatile LONG ariaStop = 0;

static HINTERNET ariaSession = nullptr;
static HINTERNET ariaConnect = nullptr;
static HANDLE ariaProcess = nullptr;
static int ariaPort = 0;
static std::string ariaSecret;

static void notify_panel() {
    HWND w = popup;

    if (w)
        PostMessageW(w,WM_APP+50,0,0);
}

static std::string utf8_of(const std::wstring& value) {
    if (value.empty())
        return {};

    int length = WideCharToMultiByte(
        CP_UTF8,0,value.c_str(),int(value.size()),
        nullptr,0,nullptr,nullptr
    );

    if (length<=0)
        return {};

    std::string result(length,'\0');

    WideCharToMultiByte(
        CP_UTF8,0,value.c_str(),int(value.size()),
        result.data(),length,nullptr,nullptr
    );

    return result;
}

static std::wstring wide_of(const std::string& value) {
    if (value.empty())
        return {};

    int length = MultiByteToWideChar(
        CP_UTF8,0,value.c_str(),int(value.size()),
        nullptr,0
    );

    if (length<=0)
        return {};

    std::wstring result(length,L'\0');

    MultiByteToWideChar(
        CP_UTF8,0,value.c_str(),int(value.size()),
        result.data(),length
    );

    return result;
}

static std::wstring history_file() {
    static std::wstring cached;
    if (!cached.empty())
        return cached;

    PWSTR local = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&local)) ||
        !local)
        return {};

    std::wstring dir = std::wstring(local)+L"\\Search WV";
    CoTaskMemFree(local);
    SHCreateDirectoryExW(nullptr,dir.c_str(),nullptr);
    cached = dir+L"\\downloads.txt";
    return cached;
}

static void split_target(
    const std::wstring& target,
    std::wstring& dir,std::wstring& name
);

static bool path_exists(const std::wstring& path) {
    return !path.empty() &&
        GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES;
}

static void load_history() {
    std::lock_guard<std::mutex> lock(sync);
    std::wstring file = history_file();
    if (file.empty())
        return;

    HANDLE handle = CreateFileW(file.c_str(),GENERIC_READ,
        FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,nullptr);
    if (handle==INVALID_HANDLE_VALUE)
        return;

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(handle,&size) || size.QuadPart<=0 ||
        size.QuadPart>4*1024*1024) {
        CloseHandle(handle);
        return;
    }

    std::string raw(size_t(size.QuadPart),'\0');
    DWORD read = 0;
    BOOL ok = ReadFile(handle,raw.data(),DWORD(raw.size()),&read,nullptr);
    CloseHandle(handle);
    if (!ok || !read)
        return;

    raw.resize(read);
    if (raw.rfind("\xEF\xBB\xBF",0)==0)
        raw.erase(0,3);

    size_t start = 0;
    int loaded = 0;
    while (start<raw.size() && loaded<100) {
        size_t end = raw.find('\n',start);
        if (end==std::string::npos)
            end = raw.size();
        std::string line = raw.substr(start,end-start);
        start = end+1;
        if (!line.empty() && line.back()=='\r')
            line.pop_back();
        size_t tab = line.find('\t');
        if (tab==std::string::npos)
            continue;

        std::wstring uri = wide_of(line.substr(0,tab));
        std::wstring target = wide_of(line.substr(tab+1));
        if (uri.size()>8191 || target.empty() || target.find_first_of(L"\r\n\t")!=std::wstring::npos)
            continue;
        if (uri.rfind(L"http://",0)!=0 && uri.rfind(L"https://",0)!=0 &&
            uri.rfind(L"ftp://",0)!=0)
            continue;

        bool duplicate = false;
        for (const auto& existing : downloads) {
            if (existing && existing->aria2 &&
                existing->path==target && existing->uri==uri) {
                duplicate = true;
                break;
            }
        }
        if (duplicate)
            continue;

        auto entry = std::make_shared<Entry>();
        entry->aria2 = true;
        entry->uri = uri;
        entry->path = target;
        split_target(target,entry->dir,entry->name);
        if (entry->dir.empty() || entry->name.empty())
            continue;

        bool filePresent = path_exists(target);
        bool controlPresent = path_exists(target+L".aria2");
        entry->ariaStatus = (filePresent && !controlPresent) ? 4 : 5;
        if (entry->ariaStatus==5)
            entry->ariaError = L"Interrupted - resume to continue";
        if (filePresent) {
            WIN32_FILE_ATTRIBUTE_DATA details{};
            if (GetFileAttributesExW(target.c_str(),
                    GetFileExInfoStandard,&details)) {
                LARGE_INTEGER size{};
                size.LowPart = details.nFileSizeLow;
                size.HighPart = (LONG)details.nFileSizeHigh;
                entry->ariaReceived = size.QuadPart;
                if (entry->ariaStatus==4)
                    entry->ariaTotal = size.QuadPart;
            }
        }

        downloads.push_back(entry);
        ++loaded;
    }
}

static void save_history() {
    if (swv_private())
        return;

    std::lock_guard<std::mutex> lock(sync);
    std::wstring file = history_file();
    if (file.empty())
        return;

    std::string data;
    int saved = 0;

    for (const auto& entry : downloads) {
        if (!entry || !entry->aria2 || entry->uri.empty() || entry->path.empty())
            continue;
        if (entry->ariaStatus==6)
            continue;
        if (entry->uri.find_first_of(L"\r\n\t")!=std::wstring::npos ||
            entry->path.find_first_of(L"\r\n\t")!=std::wstring::npos)
            continue;

        if (!data.empty())
            data += '\n';
        data += utf8_of(entry->uri);
        data += '\t';
        data += utf8_of(entry->path);
        if (++saved>=100)
            break;
    }

    std::wstring temp = file+L".tmp";
    HANDLE handle = CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,
        CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (handle==INVALID_HANDLE_VALUE)
        return;

    DWORD written = 0;
    BOOL ok = data.empty() ||
        WriteFile(handle,data.data(),DWORD(data.size()),&written,nullptr);
    CloseHandle(handle);

    if (ok)
        MoveFileExW(temp.c_str(),file.c_str(),
            MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
    else
        DeleteFileW(temp.c_str());
}

static std::string json_quote(const std::wstring& value) {
    std::string input = utf8_of(value);
    std::string result = "\"";

    for (unsigned char c : input) {
        switch (c) {
        case '"': result += "\\\""; break;
        case '\\': result += "\\\\"; break;
        case '\b': result += "\\b"; break;
        case '\f': result += "\\f"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        default:
            if (c<0x20) {
                char escaped[8]{};
                sprintf_s(escaped,"\\u%04x",unsigned(c));
                result += escaped;
            }
            else {
                result += char(c);
            }
        }
    }

    result.push_back('"');
    return result;
}

static bool parse_json_string(
    const std::string& body,size_t& pos,std::string& result
) {
    if (pos>=body.size() || body[pos]!='"')
        return false;

    ++pos;
    result.clear();

    while (pos<body.size()) {
        char c = body[pos++];

        if (c=='"')
            return true;

        if (c!='\\') {
            result += c;
            continue;
        }

        if (pos>=body.size())
            return false;

        char escaped = body[pos++];

        switch (escaped) {
        case '"': result += '"'; break;
        case '\\': result += '\\'; break;
        case '/': result += '/'; break;
        case 'b': result += '\b'; break;
        case 'f': result += '\f'; break;
        case 'n': result += '\n'; break;
        case 'r': result += '\r'; break;
        case 't': result += '\t'; break;
        case 'u': {
            if (pos+4>body.size())
                return false;

            unsigned code = 0;

            for (int k=0;k<4;++k) {
                char h = body[pos++];

                if (h>='0' && h<='9') code = code*16+unsigned(h-'0');
                else if (h>='a' && h<='f') code = code*16+unsigned(h-'a'+10);
                else if (h>='A' && h<='F') code = code*16+unsigned(h-'A'+10);
                else return false;
            }

            if (code<0x80) {
                result += char(code);
            }
            else if (code<0x800) {
                result += char(0xC0|(code>>6));
                result += char(0x80|(code&0x3F));
            }
            else {
                result += char(0xE0|(code>>12));
                result += char(0x80|((code>>6)&0x3F));
                result += char(0x80|(code&0x3F));
            }
            break;
        }
        default:
            return false;
        }
    }

    return false;
}

static bool json_value_position(
    const std::string& body,const char* key,size_t& pos
) {
    std::string token = std::string("\"")+key+"\"";
    size_t from = 0;

    while ((from=body.find(token,from))!=std::string::npos) {
        size_t i = from+token.size();

        while (i<body.size() && (body[i]==' '||body[i]=='\t'||
               body[i]=='\r'||body[i]=='\n'))
            ++i;

        if (i<body.size() && body[i]==':') {
            ++i;

            while (i<body.size() && (body[i]==' '||body[i]=='\t'||
                   body[i]=='\r'||body[i]=='\n'))
                ++i;

            pos = i;
            return true;
        }

        from += token.size();
    }

    return false;
}

static bool json_string_field(
    const std::string& body,const char* key,std::wstring& result
) {
    size_t pos = 0;

    if (!json_value_position(body,key,pos) ||
        pos>=body.size() || body[pos]!='"')
        return false;

    std::string raw;

    if (!parse_json_string(body,pos,raw))
        return false;

    result = wide_of(raw);
    return true;
}

static bool json_integer_field(
    const std::string& body,const char* key,long long& result
) {
    size_t pos = 0;

    if (!json_value_position(body,key,pos))
        return false;

    bool quoted = false;

    if (pos<body.size() && body[pos]=='"') {
        quoted = true;
        ++pos;
    }

    size_t start = pos;

    if (pos<body.size() && (body[pos]=='-'||body[pos]=='+'))
        ++pos;

    while (pos<body.size() && body[pos]>='0' && body[pos]<='9')
        ++pos;

    if (pos==start || (quoted && (pos>=body.size() || body[pos]!='"')))
        return false;

    try {
        result = std::stoll(body.substr(start,pos-start));
    }
    catch (...) {
        return false;
    }

    return true;
}

static bool json_result_string(
    const std::string& body,std::wstring& result
) {
    size_t pos = 0;

    if (!json_value_position(body,"result",pos) ||
        pos>=body.size() || body[pos]!='"')
        return false;

    std::string raw;

    if (!parse_json_string(body,pos,raw))
        return false;

    result = wide_of(raw);
    return true;
}

static std::wstring module_folder() {
    wchar_t module[32768]{};
    DWORD length = GetModuleFileNameW(nullptr,module,32768);

    if (!length || length>=32768)
        return {};

    std::wstring path(module,length);
    size_t slash = path.find_last_of(L"\\/");

    if (slash==std::wstring::npos)
        return {};

    return path.substr(0,slash+1);
}

static std::wstring aria_exe() {
    std::wstring base = module_folder();

    if (base.empty())
        return {};

    std::wstring path = base+L"aria2c.exe";

    if (GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES)
        return path;

    path = base+L"aria2\\aria2c.exe";

    if (GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES)
        return path;

    return {};
}

static std::wstring quote_arg(const std::wstring& value) {
    std::wstring result = L"\"";

    for (wchar_t c : value) {
        if (c==L'"')
            result += L"\\\"";
        else
            result += c;
    }

    result.push_back(L'"');
    return result;
}

static std::string random_secret() {
    unsigned char raw[16]{};

    if (!BCryptGenRandom(
        nullptr,raw,sizeof(raw),
        BCRYPT_USE_SYSTEM_PREFERRED_RNG
    )) {
        LARGE_INTEGER counter{};
        QueryPerformanceCounter(&counter);

        for (unsigned i=0;i<sizeof(raw);++i)
            raw[i] = (unsigned char)(
                (counter.QuadPart>>((i%8)*8)) ^
                (GetTickCount64()>>((i%8)*8))
            );
    }

    static const char hex[] = "0123456789abcdef";
    std::string result;

    for (unsigned char c : raw) {
        result += hex[c>>4];
        result += hex[c&15];
    }

    return result;
}

static bool http_post(const std::string& body,std::string& response) {
    if (!ariaConnect)
        return false;

    HINTERNET request = WinHttpOpenRequest(
        ariaConnect,L"POST",L"/jsonrpc",
        nullptr,WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,0
    );

    if (!request)
        return false;

    static const wchar_t headers[] =
        L"Content-Type: application/json\r\n";

    BOOL ok = WinHttpSendRequest(
        request,headers,(DWORD)-1L,
        (LPVOID)body.data(),(DWORD)body.size(),
        (DWORD)body.size(),0
    );

    if (ok)
        ok = WinHttpReceiveResponse(request,nullptr);

    if (ok) {
        DWORD available = 0;

        while (WinHttpQueryDataAvailable(request,&available) &&
               available>0) {
            std::string chunk(available,'\0');
            DWORD read = 0;

            if (!WinHttpReadData(
                    request,chunk.data(),available,&read
                ) || !read)
                break;

            chunk.resize(read);
            response += chunk;
        }
    }

    WinHttpCloseHandle(request);
    return ok && !response.empty();
}

static bool rpc_call(
    const char* method,const std::string& params,
    std::string& response
) {
    if (!ariaConnect)
        return false;

    response.clear();

    std::string body =
        "{\"jsonrpc\":\"2.0\",\"id\":\"swv\",\"method\":\"";

    body += method;
    body += "\",\"params\":[\"token:";
    body += ariaSecret;
    body += "\"";

    if (!params.empty()) {
        body += ",";
        body += params;
    }

    body += "]}";
    return http_post(body,response);
}

static void close_daemon_http() {
    if (ariaConnect) {
        WinHttpCloseHandle(ariaConnect);
        ariaConnect = nullptr;
    }

    if (ariaSession) {
        WinHttpCloseHandle(ariaSession);
        ariaSession = nullptr;
    }
}

static void drop_daemon(bool terminate) {
    close_daemon_http();

    if (ariaProcess) {
        if (terminate)
            TerminateProcess(ariaProcess,0);

        CloseHandle(ariaProcess);
        ariaProcess = nullptr;
    }

    ariaPort = 0;
    ariaSecret.clear();
}

static void stop_daemon() {
    if (ariaConnect) {
        std::string ignored;
        rpc_call("aria2.forceShutdown","",ignored);
    }

    if (ariaProcess)
        WaitForSingleObject(ariaProcess,600);

    drop_daemon(true);
}

static void apply_speed_limit() {
    if (!ariaConnect)
        return;

    DWORD limit = speedLimits[speed_index()];
    std::string params =
        "{\"max-overall-download-limit\":\""+std::to_string(limit)+"\"}";
    std::string ignored;
    rpc_call("aria2.changeGlobalOption",params,ignored);
}

static bool ensure_daemon() {
    if (ariaConnect) {
        if (ariaProcess &&
            WaitForSingleObject(ariaProcess,0)==WAIT_TIMEOUT)
            return true;

        drop_daemon(true);
    }

    std::wstring exe = aria_exe();

    if (exe.empty())
        return false;

    wchar_t temp[32768]{};
    DWORD tempLength = GetTempPathW(32768,temp);
    std::wstring dir = tempLength
        ? std::wstring(temp,tempLength)
        : std::wstring(L".");

    wchar_t self[32]{};
    swprintf_s(self,L"%lu",(unsigned long)GetCurrentProcessId());

    for (int attempt=0;attempt<8;++attempt) {
        int port = 20000+int(
            (GetTickCount64()+
             (unsigned long long)attempt*7919u+
             (unsigned long long)GetCurrentProcessId()*131u)%40000u
        );

        std::string secret = random_secret();

        std::wstring command =
            quote_arg(exe)+
            L" --enable-rpc=true --rpc-listen-all=false"+
            L" --rpc-listen-port="+std::to_wstring(port)+
            L" --rpc-secret="+wide_of(secret)+
            L" --stop-with-process="+self+
            L" --no-conf=true --console-log-level=warn"+
            L" --summary-interval=0 --download-result=hide"+
            L" -c -x 16 -s 16 -k 1M --max-tries=0 --retry-wait=3"+
            L" -d "+quote_arg(dir);

        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESHOWWINDOW;
        startup.wShowWindow = SW_HIDE;

        PROCESS_INFORMATION process{};

        if (!CreateProcessW(
            exe.c_str(),command.data(),nullptr,nullptr,FALSE,
            CREATE_NO_WINDOW,nullptr,nullptr,
            &startup,&process
        ))
            continue;

        CloseHandle(process.hThread);
        ariaProcess = process.hProcess;
        ariaPort = port;
        ariaSecret = secret;

        ariaSession = WinHttpOpen(
            L"SearchWV/1.0",WINHTTP_ACCESS_TYPE_NO_PROXY,
            WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0
        );

        if (!ariaSession) {
            drop_daemon(true);
            continue;
        }

        WinHttpSetTimeouts(ariaSession,1000,1000,1500,2500);

        ariaConnect = WinHttpConnect(
            ariaSession,L"127.0.0.1",(INTERNET_PORT)port,0
        );

        if (!ariaConnect) {
            drop_daemon(true);
            continue;
        }

        bool ready = false;

        for (int i=0;i<40;++i) {
            if (WaitForSingleObject(ariaProcess,0)==WAIT_OBJECT_0)
                break;

            std::string response;

            if (rpc_call("aria2.getVersion","",response) &&
                response.find("\"result\"")!=std::string::npos) {
                ready = true;
                break;
            }

            Sleep(50);
        }

        if (ready) {
            apply_speed_limit();
            return true;
        }

        drop_daemon(true);
    }

    return false;
}

static void split_target(
    const std::wstring& target,
    std::wstring& dir,std::wstring& name
) {
    size_t slash = target.find_last_of(L"\\/");

    if (slash==std::wstring::npos) {
        dir.clear();
        name = target;
        return;
    }

    dir = target.substr(0,slash);
    name = target.substr(slash+1);

    if (dir.empty() && !target.empty() && target[0]==L'\\')
        dir = L"\\";
}

static bool start_aria_job(
    const EntryPtr& entry,std::wstring& gid,std::wstring& error
) {
    std::wstring uri,cookie,dir,name;

    {
        std::lock_guard<std::mutex> lock(sync);
        uri = entry->uri;
        cookie = entry->cookie;
        dir = entry->dir;
        name = entry->name;
    }

    if (!ensure_daemon()) {
        error = L"aria2c could not start";
        return false;
    }

    std::string params =
        "["+json_quote(uri)+"],"+
        "{\"dir\":"+json_quote(dir)+
        ",\"out\":"+json_quote(name);

    if (!cookie.empty())
        params += ",\"header\":["+json_quote(L"Cookie: "+cookie)+"]";

    params += "}";

    std::string response;

    if (!rpc_call("aria2.addUri",params,response)) {
        error = L"Download service did not respond";
        return false;
    }

    if (response.find("\"error\"")!=std::string::npos) {
        std::wstring message;

        if (json_string_field(response,"message",message))
            error = message;
        else
            error = L"Could not start download";

        return false;
    }

    if (!json_result_string(response,gid) || gid.empty()) {
        error = L"Download service returned no id";
        return false;
    }

    return true;
}

static void remove_partial(const std::wstring& path) {
    std::wstring control = path+L".aria2";

    for (int i=0;i<12;++i) {
        DeleteFileW(path.c_str());
        DeleteFileW(control.c_str());

        if (GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES &&
            GetFileAttributesW(control.c_str())==INVALID_FILE_ATTRIBUTES)
            break;

        Sleep(50);
    }
}

static void process_aria_command(const AriaCommand& command) {
    EntryPtr entry = command.entry;

    if (command.kind==ARIA_LIMIT) {
        apply_speed_limit();
        return;
    }

    if (!entry)
        return;

    if (command.kind==ARIA_ADD) {
        std::wstring gid,error;

        if (start_aria_job(entry,gid,error)) {
            std::lock_guard<std::mutex> lock(sync);
            entry->gid = gid;
            entry->ariaStatus = 1;
            entry->ariaError.clear();
        }
        else {
            std::lock_guard<std::mutex> lock(sync);
            entry->ariaStatus = 5;
            entry->ariaError = error;
        }

        notify_panel();
        return;
    }

    if (command.kind==ARIA_PAUSE) {
        std::wstring gid;
        int state = 0;

        {
            std::lock_guard<std::mutex> lock(sync);
            gid = entry->gid;
            state = entry->ariaStatus;
        }

        if (!gid.empty() && state<=2) {
            std::string response;

            if (rpc_call(
                    "aria2.forcePause",json_quote(gid),response
                ) && response.find("\"error\"")==std::string::npos) {
                std::lock_guard<std::mutex> lock(sync);

                if (entry->gid==gid)
                    entry->ariaStatus = 3;
            }
        }

        notify_panel();
        return;
    }

    if (command.kind==ARIA_RESUME) {
        std::wstring gid;
        int state = 0;

        {
            std::lock_guard<std::mutex> lock(sync);
            gid = entry->gid;
            state = entry->ariaStatus;
        }

        if (state==3 && !gid.empty()) {
            std::string response;

            if (rpc_call(
                    "aria2.unpause",json_quote(gid),response
                ) && response.find("\"error\"")==std::string::npos) {
                std::lock_guard<std::mutex> lock(sync);

                if (entry->gid==gid)
                    entry->ariaStatus = 1;
            }
        }
        else {
            if (!gid.empty()) {
                std::string ignored;
                rpc_call(
                    "aria2.removeDownloadResult",json_quote(gid),ignored
                );
            }

            std::wstring newGid,error;

            if (start_aria_job(entry,newGid,error)) {
                std::lock_guard<std::mutex> lock(sync);
                entry->gid = newGid;
                entry->ariaStatus = 1;
                entry->ariaError.clear();
            }
            else {
                std::lock_guard<std::mutex> lock(sync);
                entry->ariaStatus = 5;
                entry->ariaError = error;
            }
        }

        notify_panel();
        return;
    }

    if (command.kind==ARIA_STOP) {
        std::wstring gid,path;
        int state = 0;

        {
            std::lock_guard<std::mutex> lock(sync);
            gid = entry->gid;
            path = entry->path;
            state = entry->ariaStatus;
        }

        if (state==4)
            return;

        bool complete = false;

        if (!gid.empty()) {
            std::string statusResponse;

            if (rpc_call(
                    "aria2.tellStatus",json_quote(gid),statusResponse
                ) && statusResponse.find("\"error\"")==std::string::npos) {
                std::wstring value;
                json_string_field(statusResponse,"status",value);

                if (value==L"complete")
                    complete = true;
            }

            if (!complete) {
                std::string ignored;
                rpc_call("aria2.forceRemove",json_quote(gid),ignored);
                rpc_call(
                    "aria2.removeDownloadResult",json_quote(gid),ignored
                );
            }
        }

        if (complete) {
            std::lock_guard<std::mutex> lock(sync);
            entry->ariaStatus = 4;
        }
        else {
            remove_partial(path);

            std::lock_guard<std::mutex> lock(sync);
            entry->ariaStatus = 6;
            entry->gid.clear();
        }

        notify_panel();
    }
}

static void poll_aria() {
    std::vector<std::pair<EntryPtr,std::wstring>> jobs;

    {
        std::lock_guard<std::mutex> lock(sync);

        for (const auto& entry : downloads) {
            if (!entry || !entry->aria2 || entry->gid.empty())
                continue;

            if (entry->ariaStatus>=0 && entry->ariaStatus<=2)
                jobs.emplace_back(entry,entry->gid);
        }
    }

    if (jobs.empty())
        return;

    for (const auto& job : jobs) {
        std::string response;

        if (!rpc_call(
                "aria2.tellStatus",json_quote(job.second),response
            )) {
            drop_daemon(true);
            std::lock_guard<std::mutex> lock(sync);

            for (const auto& entry : downloads) {
                if (entry && entry->aria2 &&
                    entry->ariaStatus<=2 && !entry->gid.empty()) {
                    entry->ariaStatus = 5;
                    entry->ariaError = L"Download service stopped";
                }
            }

            notify_panel();
            return;
        }

        if (response.find("\"error\"")!=std::string::npos) {
            std::wstring message;

            if (!json_string_field(response,"message",message))
                message = L"Download error";

            std::lock_guard<std::mutex> lock(sync);

            if (job.first->gid==job.second) {
                job.first->ariaStatus = 5;
                job.first->ariaError = message;
            }

            continue;
        }

        std::wstring status;
        json_string_field(response,"status",status);

        long long total = -1, completed = 0;
        json_integer_field(response,"totalLength",total);
        json_integer_field(response,"completedLength",completed);

        int mapped = 1;

        if (status==L"active") mapped = 1;
        else if (status==L"waiting") mapped = 2;
        else if (status==L"paused") mapped = 3;
        else if (status==L"complete") mapped = 4;
        else if (status==L"error") mapped = 5;
        else if (status==L"removed") mapped = 6;

        std::wstring error;

        if (mapped==5) {
            std::wstring message;
            long long code = 0;

            if (json_string_field(response,"errorMessage",message))
                error = message;
            else
                error = L"Download error";

            if (json_integer_field(response,"errorCode",code)) {
                error += L" (code "+std::to_wstring(code)+L")";
            }
        }

        {
            std::lock_guard<std::mutex> lock(sync);

            if (job.first->gid==job.second) {
                job.first->ariaStatus = mapped;
                job.first->ariaTotal = total;
                job.first->ariaReceived = completed;

                if (mapped==5)
                    job.first->ariaError = error;
            }
        }
    }

    notify_panel();
}

static DWORD WINAPI aria_worker(LPVOID) {
    while (!InterlockedCompareExchange(&ariaStop,0,0)) {
        std::deque<AriaCommand> local;

        {
            std::lock_guard<std::mutex> lock(sync);
            local.swap(ariaCommands);
        }

        for (const auto& command : local) {
            if (InterlockedCompareExchange(&ariaStop,0,0))
                break;

            process_aria_command(command);
        }

        if (InterlockedCompareExchange(&ariaStop,0,0))
            break;

        poll_aria();
        save_history();

        bool active = false;

        {
            std::lock_guard<std::mutex> lock(sync);

            for (const auto& entry : downloads) {
                if (entry && entry->aria2 &&
                    !entry->gid.empty() && entry->ariaStatus<=2) {
                    active = true;
                    break;
                }
            }
        }

        WaitForSingleObject(ariaWake,active ? 500u : INFINITE);
    }

    stop_daemon();
    return 0;
}

static bool queue_aria(const EntryPtr& entry,AriaCommandKind kind) {
    std::lock_guard<std::mutex> lock(sync);

    if (!entry || !entry->aria2)
        return false;

    if (!ariaWake)
        ariaWake = CreateEventW(nullptr,FALSE,FALSE,nullptr);

    if (!ariaWake)
        return false;

    if (!ariaThread)
        ariaThread = CreateThread(
            nullptr,0,aria_worker,nullptr,0,nullptr
        );

    if (!ariaThread)
        return false;

    ariaCommands.push_back({kind,entry});
    SetEvent(ariaWake);
    return true;
}

static bool queue_speed_limit() {
    std::lock_guard<std::mutex> lock(sync);

    if (!ariaWake)
        ariaWake = CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if (!ariaWake)
        return false;
    if (!ariaThread)
        ariaThread = CreateThread(nullptr,0,aria_worker,nullptr,0,nullptr);
    if (!ariaThread)
        return false;

    ariaCommands.push_back({ARIA_LIMIT,nullptr});
    SetEvent(ariaWake);
    return true;
}

bool aria2_add(
    const std::wstring& uri,
    const std::wstring& target,
    const std::wstring& cookies
) {
    if (aria_exe().empty())
        return false;

    auto entry = std::make_shared<Entry>();
    entry->aria2 = true;
    entry->uri = uri;
    entry->cookie = cookies;
    entry->path = target;
    split_target(target,entry->dir,entry->name);

    if (entry->dir.empty() || entry->name.empty())
        return false;

    {
        std::lock_guard<std::mutex> lock(sync);
        downloads.insert(downloads.begin(),entry);
    }

    if (!queue_aria(entry,ARIA_ADD)) {
        std::lock_guard<std::mutex> lock(sync);
        entry->ariaStatus = 5;
        entry->ariaError = L"Download service unavailable";
    }

    notify_panel();
    return true;
}

void track_web(ICoreWebView2DownloadOperation* raw) {
    if (!raw) return;

    Operation op = raw;
    EventRegistrationToken changed{};

    op->add_StateChanged(
        Callback<ICoreWebView2StateChangedEventHandler>(
            [](ICoreWebView2DownloadOperation*,IUnknown*)->HRESULT {
                if(popup)InvalidateRect(popup,nullptr,FALSE);
                return S_OK;
            }).Get(),&changed);

    auto entry = std::make_shared<Entry>();
    entry->op = op;

    {
        std::lock_guard<std::mutex> lock(sync);
        downloads.insert(downloads.begin(),entry);

        // Bound terminal entries, keeping active and resumable items.
        for(size_t i=downloads.size(); downloads.size()>100 && i>1;) {
            auto item=downloads[--i];
            if(!item)continue;
            if(item->aria2){
                if(item->ariaStatus==4 || item->ariaStatus==5 ||
                   item->ariaStatus==6)
                    downloads.erase(downloads.begin()+i);
                continue;
            }
            if(!item->op)continue;
            COREWEBVIEW2_DOWNLOAD_STATE state{};
            BOOL resumable=FALSE;
            if(FAILED(item->op->get_State(&state)))continue;
            if(state==COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED ||
               (state==COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED &&
                SUCCEEDED(item->op->get_CanResume(&resumable)) && !resumable))
                downloads.erase(downloads.begin()+i);
        }
    }

    if (popup)
        InvalidateRect(popup,nullptr,FALSE);
}

extern "C" void swvd_clear_history(void) {
    {
        std::lock_guard<std::mutex> lock(sync);
        downloads.clear();
    }
    save_history();
    if (popup)
        InvalidateRect(popup,nullptr,FALSE);
}

extern "C" void swvd_shutdown(void) {
    InterlockedExchange(&ariaStop,1);

    if (ariaWake)
        SetEvent(ariaWake);

    if (ariaThread) {
        if (WaitForSingleObject(ariaThread,3000)!=WAIT_OBJECT_0)
            TerminateThread(ariaThread,0);

        CloseHandle(ariaThread);
        ariaThread = nullptr;
    }

    save_history();

    if (ariaWake) {
        CloseHandle(ariaWake);
        ariaWake = nullptr;
    }
}

static void add_button(
    HDC dc,
    RECT r,
    int action,
    const EntryPtr& entry,
    const Theme& p
) {
    int index = int(buttons.size());

    buttons.push_back({r,action,entry});

    bool hover = hovered == index;

    bool down =
        pressed == entry &&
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

    std::lock_guard<std::mutex> guard(sync);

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

    if(searchBox) {
        MoveWindow(searchBox,S(13),S(58),width-S(26),S(34),TRUE);
        ShowWindow(searchBox,SW_SHOW);
    }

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

    speedRect = {width-S(196),S(18),width-S(47),S(43)};
    box(dc,speedRect,p.bg,p.border,S(12));
    text(dc,speedRect,speedNames[speed_index()],swvSmallFont,p.muted,
        DT_CENTER|DT_VCENTER|DT_SINGLELINE);

    bool ticking=GetTickCount64()<noticeTime;

    filterRect[0]={S(13),S(98),S(79),S(128)};
    filterRect[1]={S(84),S(98),S(150),S(128)};
    filterRect[2]={S(155),S(98),S(245),S(128)};
    clearCompletedRect={width-S(244),S(98),width-S(127),S(128)};
    clearAllRect={width-S(122),S(98),width-S(13),S(128)};

    static const wchar_t* filterNames[3]={L"All",L"Active",L"Completed"};
    for(int i=0;i<3;i++) {
        box(dc,filterRect[i],downloadFilter==i?p.hover:p.card,
            downloadFilter==i?p.accent:p.border,S(12));
        text(dc,filterRect[i],filterNames[i],swvSmallFont,
            downloadFilter==i?p.accent:p.muted,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    }
    box(dc,clearCompletedRect,p.card,p.border,S(12));
    text(dc,clearCompletedRect,L"Clear done",swvSmallFont,p.muted,
        DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    box(dc,clearAllRect,p.card,p.border,S(12));
    text(dc,clearAllRect,L"Clear all",swvSmallFont,p.danger,
        DT_CENTER|DT_VCENTER|DT_SINGLELINE);

    std::vector<int> matched;
    for(int i=0;i<int(downloads.size());i++) {
        if(download_matches(downloads[i]))matched.push_back(i);
    }

    int count=int(matched.size());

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

    int y = S(136);

    for (
        int i=offset;
        i<count && i<offset+3;
        ++i
    ) {
        EntryPtr entry = downloads[matched[i]];

        if (!entry) continue;

        bool running = false;
        bool done = false;
        bool paused = false;
        bool canceled = false;
        bool resumable = false;
        INT64 received = 0;
        INT64 total = -1;
        std::wstring path;

        if (entry->aria2) {
            path = entry->path;
            received = entry->ariaReceived;
            total = entry->ariaTotal;

            switch (entry->ariaStatus) {
            case 0:
            case 1:
            case 2:
                running = true;
                break;
            case 3:
                paused = true;
                resumable = true;
                break;
            case 4:
                done = true;
                break;
            case 5:
                resumable = true;
                break;
            case 6:
                canceled = true;
                break;
            }
        }
        else {
            if (!entry->op) continue;

            COREWEBVIEW2_DOWNLOAD_STATE state{};

            if (FAILED(entry->op->get_State(&state)))
                continue;

            COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON reason{};
            entry->op->get_InterruptReason(&reason);

            BOOL canResume = FALSE;
            entry->op->get_CanResume(&canResume);
            resumable = canResume != FALSE;

            entry->op->get_BytesReceived(&received);
            entry->op->get_TotalBytesToReceive(&total);

            running =
                state ==
                COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS;

            ticking = ticking || running;

            done =
                state ==
                COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED;

            paused =
                state ==
                COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED &&
                reason ==
                COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_USER_PAUSED;

            canceled =
                state ==
                COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED &&
                reason ==
                COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_USER_CANCELED;

            path = path_of(entry->op.Get());
        }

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
            add_button(dc,left,0,entry,p);
            add_button(dc,right,2,entry,p);
        }
        else if (done) {
            add_button(dc,left,3,entry,p);
            add_button(dc,right,4,entry,p);
        }
        else if (!canceled &&
                 (paused || resumable)) {

            if (resumable)
                add_button(dc,left,1,entry,p);

            add_button(dc,right,2,entry,p);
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
            L"Stop download",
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

static void open_completed(const std::wstring& path,int action) {
    DWORD attrs = GetFileAttributesW(path.c_str());

    if (attrs==INVALID_FILE_ATTRIBUTES ||
        (attrs&FILE_ATTRIBUTE_DIRECTORY)) {
        status(L"File no longer exists");
        return;
    }

    HRESULT result = E_FAIL;

    if (action==4) {
        PIDLIST_ABSOLUTE item = nullptr;

        result = SHParseDisplayName(
            path.c_str(),nullptr,&item,0,nullptr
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

        result = ShellExecuteExW(&info) ? S_OK : E_FAIL;
    }

    if (FAILED(result))
        status(L"Action unavailable");
    else
        noticeTime = 0;

    if (popup)
        InvalidateRect(popup,nullptr,FALSE);
}

static void execute(
    const EntryPtr& entry,int action
) {
    if (!entry) return;

    if (entry->aria2) {
        if (action==0 || action==1 || action==2) {
            int state = 0;

            {
                std::lock_guard<std::mutex> lock(sync);
                state = entry->ariaStatus;
            }

            if (action==0 && (state<0 || state>2)) {
                status(L"Nothing to pause");
                return;
            }

            if (action==1 && state!=3 && state!=5) {
                status(L"Resume unavailable");
                return;
            }

            if (action==2 && state==4)
                return;

            AriaCommandKind kind =
                action==0 ? ARIA_PAUSE :
                action==1 ? ARIA_RESUME : ARIA_STOP;

            if (!queue_aria(entry,kind)) {
                status(L"Download service unavailable");
                return;
            }

            noticeTime = 0;

            if (popup)
                InvalidateRect(popup,nullptr,FALSE);

            return;
        }

        int state = 0;

        {
            std::lock_guard<std::mutex> lock(sync);
            state = entry->ariaStatus;
        }

        if (state!=4 || entry->path.empty())
            return;

        open_completed(entry->path,action);
        return;
    }

    if (!entry->op) return;

    COREWEBVIEW2_DOWNLOAD_STATE state{};

    if (FAILED(entry->op->get_State(&state))) {
        status(L"Download unavailable");
        return;
    }

    HRESULT result = E_FAIL;

    switch (action) {

    case 0:
        if (state ==
            COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS)
            result = entry->op->Pause();

        break;

    case 1: {
        BOOL available = FALSE;
        entry->op->get_CanResume(&available);

        if (!available) {
            status(L"Resume unavailable");
            return;
        }

        result = entry->op->Resume();
        break;
    }

    case 2:
        if (state !=
            COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED)
            result = entry->op->Cancel();

        break;

    case 3:
    case 4: {
        if (state !=
            COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED)
            return;

        open_completed(path_of(entry->op.Get()),action);
        return;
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

        searchBox=CreateWindowExW(0,L"EDIT",L"",
            WS_CHILD|ES_AUTOHSCROLL,
            S(13),S(58),S(394),S(34),w,NULL,GetModuleHandleW(nullptr),nullptr);
        if(searchBox) {
            SendMessageW(searchBox,WM_SETFONT,(WPARAM)normal,TRUE);
            SendMessageW(searchBox,EM_SETLIMITTEXT,255,0);
            SendMessageW(searchBox,EM_SETCUEBANNER,TRUE,(LPARAM)L"Search downloads");
        }

        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_CTLCOLOREDIT:
        if((HWND)lp==searchBox) {
            auto p=colors();
            SetTextColor((HDC)wp,p.text);
            SetBkColor((HDC)wp,p.card);
            static HBRUSH searchBrush=nullptr;
            if(searchBrush)DeleteObject(searchBrush);
            searchBrush=CreateSolidBrush(p.card);
            return (LRESULT)searchBrush;
        }
        break;

    case WM_COMMAND:
        if((HWND)lp==searchBox && HIWORD(wp)==EN_CHANGE) {
            GetWindowTextW(searchBox,searchQuery,256);
            offset=0;
            InvalidateRect(w,nullptr,FALSE);
            return 0;
        }
        break;

    case WM_PAINT:
        paint(w);
        return 0;

    case WM_APP+50:
        InvalidateRect(w,nullptr,FALSE);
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

    case WM_MOUSEWHEEL: {
        std::lock_guard<std::mutex> lock(sync);
        offset = std::clamp(
            offset+
            (GET_WHEEL_DELTA_WPARAM(wp)<0?1:-1),
            0,
            std::max(0,int(downloads.size())-3)
        );

        hovered = -1;
        InvalidateRect(w,nullptr,FALSE);
        return 0;
    }

    case WM_LBUTTONDOWN: {
        POINT pt{
            GET_X_LPARAM(lp),
            GET_Y_LPARAM(lp)
        };

        for (const auto& button:buttons) {
            if (PtInRect(&button.bounds,pt)) {
                pressed = button.entry;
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

        for(int i=0;i<3;i++) {
            if(PtInRect(&filterRect[i],pt)) {
                downloadFilter=i;
                offset=0;
                InvalidateRect(w,nullptr,FALSE);
                return 0;
            }
        }

        if(PtInRect(&clearAllRect,pt)) {
            {
                std::lock_guard<std::mutex> lock(sync);
                downloads.clear();
            }
            save_history();
            offset=0;
            noticeTime=GetTickCount64()+4000;
            InvalidateRect(w,nullptr,FALSE);
            return 0;
        }

        if(PtInRect(&clearCompletedRect,pt)) {
            {
                std::lock_guard<std::mutex> lock(sync);
                downloads.erase(std::remove_if(downloads.begin(),downloads.end(),[](const EntryPtr& entry){
                    if(!entry)return true;
                    if(entry->aria2)return entry->ariaStatus==4;
                    if(!entry->op)return true;
                    COREWEBVIEW2_DOWNLOAD_STATE state{};
                    return SUCCEEDED(entry->op->get_State(&state))&&state==COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED;
                }),downloads.end());
            }
            save_history();
            offset=0;
            noticeTime=GetTickCount64()+4000;
            InvalidateRect(w,nullptr,FALSE);
            return 0;
        }

        auto selected = pressed;
        int action = pressedAction;

        pressed.reset();
        pressedAction = -1;

        if (GetCapture()==w)
            ReleaseCapture();

        if (selected) {
            bool valid = false;

            for (const auto& button:buttons) {
                if (
                    button.entry == selected &&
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

        if (PtInRect(&speedRect,pt)) {
            int next=0;

            {
                std::lock_guard<std::mutex> lock(sync);
                next=(speed_index()+1)%4;
                speedLimitIndex=next;
                DWORD value=DWORD(next);
                RegSetKeyValueW(HKEY_CURRENT_USER,L"Software\\Search WV",
                    L"DownloadLimitIndex",REG_DWORD,&value,sizeof(value));
            }

            queue_speed_limit();
            InvalidateRect(w,nullptr,FALSE);
            return 0;
        }

        if (PtInRect(&close,pt))
            DestroyWindow(w);
        else if (PtInRect(&folder,pt))
            open_folder();

        return 0;
    }

    case WM_CAPTURECHANGED:
        pressed.reset();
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
        pressed.reset();

        if (heading) DeleteObject(heading);
        if (normal) DeleteObject(normal);
        if (swvSmallFont) DeleteObject(swvSmallFont);

        heading = normal = swvSmallFont = nullptr;

        popup = nullptr;
        searchBox = nullptr;
        searchQuery[0]=0;
        downloadFilter=0;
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

    static bool historyLoaded = false;
    if (!historyLoaded) {
        historyLoaded = true;
        if (!swv_private())
            load_history();
    }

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
    // Downloads are tracked by the adapter's DownloadStarting handler, which
    // chooses between the aria2 service and a tracked WebView2 download.
    (void)web;
}
