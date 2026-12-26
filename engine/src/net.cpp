#include "net.h"

#include "util.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace swv {

bool is_http_url(std::string_view url) {
    return starts_with_ci(url, "http://") || starts_with_ci(url, "https://");
}

bool is_file_url(std::string_view url) {
    return starts_with_ci(url, "file:");
}

static std::string percent_decode(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            int hi = hex_digit(s[i + 1]);
            int lo = hex_digit(s[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back((char)((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(s[i]);
    }
    return out;
}

static std::string percent_encode_path(std::string_view s) {
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                    c == '/' || c == ':' || c == '-' || c == '_' || c == '.' || c == '~' || c == '+' ||
                    c == '@' || c == '!' || c == '$' || c == '&' || c == '\'' || c == '(' || c == ')' ||
                    c == '*' || c == ',' || c == ';' || c == '=';
        if (safe) {
            out.push_back((char)c);
        } else {
            out.push_back('%');
            out.push_back(kHex[c >> 4]);
            out.push_back(kHex[c & 0xF]);
        }
    }
    return out;
}

std::string file_url_to_path(std::string_view url) {
    std::string_view s = url;
    if (starts_with_ci(s, "file:")) s.remove_prefix(5);
    // Drop query / fragment.
    size_t cut = s.find_first_of("?#");
    if (cut != std::string_view::npos) s = s.substr(0, cut);
    std::string rest;
    if (s.size() >= 3 && s[0] == '/' && s[1] == '/' && s[2] == '/') {
        rest = percent_decode(s.substr(3));
    } else if (s.size() >= 2 && s[0] == '/' && s[1] == '/') {
        // UNC path: file://server/share/file
        rest = "//" + percent_decode(s.substr(2));
    } else if (!s.empty() && s[0] == '/') {
        rest = percent_decode(s.substr(1));
    } else {
        rest = percent_decode(s);
    }
    return rest;
}

std::string path_to_file_url(std::string_view path) {
    std::error_code ec;
    std::filesystem::path p(utf8_to_utf16(path));
    std::filesystem::path abs = std::filesystem::absolute(p, ec);
    if (ec) abs = p;
    std::wstring w = abs.generic_wstring();
    std::string u = utf16_to_utf8(w);
    std::string out = "file:///";
    if (u.size() >= 2 && u[0] == '/' && u[1] == '/') {
        out = "file:"; // UNC
    }
    return out + percent_encode_path(u);
}

static std::wstring normalize_http_path(std::wstring p) {
    std::wstring query;
    size_t q = p.find(L'?');
    if (q != std::wstring::npos) {
        query = p.substr(q);
        p = p.substr(0, q);
    }
    std::vector<std::wstring> parts;
    size_t i = 0;
    while (i <= p.size()) {
        size_t slash = p.find(L'/', i);
        std::wstring seg = (slash == std::wstring::npos) ? p.substr(i) : p.substr(i, slash - i);
        if (seg == L".") {
            // skip
        } else if (seg == L"..") {
            if (!parts.empty()) parts.pop_back();
        } else if (!seg.empty()) {
            parts.push_back(seg);
        }
        if (slash == std::wstring::npos) break;
        i = slash + 1;
    }
    std::wstring out = L"/";
    for (size_t k = 0; k < parts.size(); ++k) {
        if (k) out += L'/';
        out += parts[k];
    }
    if (!query.empty()) out += query;
    return out;
}

static std::string resolve_http(std::string_view base, std::string_view ref) {
    std::wstring wbase = utf8_to_utf16(base);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t scheme[16] = {}, host[256] = {}, path[4096] = {}, extra[2048] = {};
    uc.lpszScheme = scheme; uc.dwSchemeLength = 16;
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 4096;
    uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = 2048;
    if (!WinHttpCrackUrl(wbase.c_str(), 0, 0, &uc)) return std::string(ref);
    std::wstring base_path = std::wstring(path) + extra;
    if (base_path.empty()) base_path = L"/";
    std::wstring wref = utf8_to_utf16(ref);
    std::wstring newpath;
    if (!wref.empty() && wref[0] == L'/') {
        newpath = wref;
    } else if (!wref.empty() && (wref[0] == L'?' || wref[0] == L'#')) {
        size_t q = base_path.find_first_of(wref[0] == L'?' ? L"?#" : L"#");
        std::wstring trimmed = (q == std::wstring::npos ? base_path : base_path.substr(0, q));
        if (wref[0] == L'#') {
            size_t qm = trimmed.find(L'?');
            if (qm != std::wstring::npos) trimmed = trimmed.substr(0, qm);
        }
        newpath = trimmed + wref;
    } else {
        size_t slash = base_path.find_last_of(L'/');
        std::wstring dir = (slash == std::wstring::npos) ? L"/" : base_path.substr(0, slash + 1);
        newpath = dir + wref;
    }
    newpath = normalize_http_path(newpath);
    std::wstring out = std::wstring(scheme) + L"://" + host;
    bool default_port = (uc.nScheme == INTERNET_SCHEME_HTTP && uc.nPort == 80) ||
                        (uc.nScheme == INTERNET_SCHEME_HTTPS && uc.nPort == 443);
    if (!default_port && uc.nPort != 0) out += L":" + std::to_wstring(uc.nPort);
    out += newpath;
    return utf16_to_utf8(out);
}

std::string resolve_url(std::string_view base, std::string_view ref) {
    std::string r = trim(ref);
    if (r.empty()) return std::string(base);
    if (r.find("://") != std::string::npos) return r;
    if (starts_with_ci(r, "file:")) return r;
    if (starts_with_ci(r, "about:") || starts_with_ci(r, "data:") || starts_with_ci(r, "javascript:")) return r;
    if (base.empty()) return r;
    if (is_http_url(base)) {
        if (r.size() >= 2 && r[0] == '/' && r[1] == '/') {
            std::string scheme = starts_with_ci(base, "https:") ? "https:" : "http:";
            return scheme + r;
        }
        return resolve_http(base, r);
    }
    // File URL or plain path base.
    bool base_file = is_file_url(base);
    std::string bp = base_file ? file_url_to_path(base) : std::string(base);
    size_t cut = bp.find_first_of("?#");
    if (cut != std::string::npos) bp = bp.substr(0, cut);
    std::string rp = r;
    size_t rcut = rp.find_first_of("?#");
    std::string suffix;
    if (rcut != std::string::npos) { suffix = rp.substr(rcut); rp = rp.substr(0, rcut); }
    std::wstring joined;
    if (!rp.empty() && (rp[0] == '/' || rp[0] == '\\')) {
        // Root-relative on a drive path.
        if (bp.size() >= 2 && bp[1] == ':') joined = utf8_to_utf16(bp.substr(0, 2)) + L"/" + utf8_to_utf16(rp);
        else joined = utf8_to_utf16(rp);
    } else {
        std::string dir;
        size_t slash = bp.find_last_of("/\\");
        dir = (slash == std::string::npos) ? std::string() : bp.substr(0, slash + 1);
        joined = utf8_to_utf16(dir + rp);
    }
    std::error_code ec;
    std::filesystem::path norm = std::filesystem::path(joined).lexically_normal();
    std::string out = utf16_to_utf8(norm.wstring());
    if (out.size() >= 2 && out[0] == '\\' && out[1] == '\\') out = out.substr(2);
    out += suffix;
    if (base_file) return path_to_file_url(out);
    return out;
}

static void parse_content_type(const std::string& raw, std::string* media, std::string* charset) {
    size_t semi = raw.find(';');
    *media = ascii_lower(trim(semi == std::string::npos ? std::string_view(raw) : std::string_view(raw).substr(0, semi)));
    charset->clear();
    size_t i = semi == std::string::npos ? raw.size() : semi + 1;
    while (i < raw.size()) {
        size_t next = raw.find(';', i);
        std::string_view part(raw.data() + i, (next == std::string::npos ? raw.size() : next) - i);
        std::string p = trim(part);
        std::string low = ascii_lower(p);
        if (low.rfind("charset", 0) == 0) {
            size_t eq = p.find('=');
            if (eq != std::string::npos) {
                std::string v = trim(std::string_view(p).substr(eq + 1));
                if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') || (v.front() == '\'' && v.back() == '\''))) {
                    v = v.substr(1, v.size() - 2);
                }
                *charset = ascii_lower(trim(v));
            }
        }
        if (next == std::string::npos) break;
        i = next + 1;
    }
}

static std::string guess_media_type(const std::string& path) {
    std::string low = ascii_lower(path);
    size_t dot = low.find_last_of('.');
    std::string ext = dot == std::string::npos ? std::string() : low.substr(dot);
    if (ext == ".html" || ext == ".htm" || ext == ".xhtml" || ext == ".shtml") return "text/html";
    if (ext == ".css") return "text/css";
    if (ext == ".js" || ext == ".mjs") return "application/javascript";
    if (ext == ".json") return "application/json";
    if (ext == ".txt") return "text/plain";
    if (ext == ".svg") return "image/svg+xml";
    if (ext == ".png") return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".gif") return "image/gif";
    return "application/octet-stream";
}

static Resource load_file(const std::string& path, const std::string& display_url) {
    Resource r;
    r.final_url = display_url;
    r.content_type = guess_media_type(path);
    std::wstring wpath = utf8_to_utf16(path);
    HANDLE h = CreateFileW(wpath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        r.error = "Cannot open file: " + path + " (error " + std::to_string(GetLastError()) + ")";
        return r;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size)) {
        CloseHandle(h);
        r.error = "Cannot stat file: " + path;
        return r;
    }
    if (size.QuadPart > 64LL * 1024 * 1024) {
        CloseHandle(h);
        r.error = "File too large: " + path;
        return r;
    }
    r.bytes.resize((size_t)size.QuadPart);
    DWORD total = 0;
    while (total < r.bytes.size()) {
        DWORD got = 0;
        DWORD want = (DWORD)std::min<size_t>(r.bytes.size() - total, 1u << 20);
        if (!ReadFile(h, r.bytes.data() + total, want, &got, nullptr) || got == 0) break;
        total += got;
    }
    r.bytes.resize(total);
    CloseHandle(h);
    r.ok = true;
    r.status = 200;
    return r;
}

namespace {

// Shared WinHTTP state. Reusing one session and per-host connect handles lets
// WinHTTP keep sockets alive across stylesheets, scripts and page reloads
// instead of opening a fresh TCP/TLS connection for every resource. The
// handles are deliberately kept for the process lifetime (small, bounded by
// the number of distinct hosts visited).
struct HttpState {
    std::mutex mu;
    HINTERNET session = nullptr;
    std::unordered_map<std::wstring, HINTERNET> connects;
};

HttpState& http_state() {
    static HttpState* state = new HttpState();
    return *state;
}

HINTERNET shared_session() {
    HttpState& st = http_state();
    std::lock_guard<std::mutex> lk(st.mu);
    if (st.session) return st.session;
    HINTERNET session = WinHttpOpen(L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) SearchWVEngine/0.2",
                                    WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                    WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        session = WinHttpOpen(L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) SearchWVEngine/0.2",
                              WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                              WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (session) {
        WinHttpSetTimeouts(session, 15000, 15000, 30000, 30000);
        st.session = session;
    }
    return session;
}

HINTERNET shared_connect(HINTERNET session, const wchar_t* host, INTERNET_PORT port) {
    HttpState& st = http_state();
    std::wstring key = host;
    key += L":";
    key += std::to_wstring(port);
    std::lock_guard<std::mutex> lk(st.mu);
    auto it = st.connects.find(key);
    if (it != st.connects.end()) return it->second;
    HINTERNET conn = WinHttpConnect(session, host, port, 0);
    if (conn) st.connects.emplace(std::move(key), conn);
    return conn;
}

} // namespace

static Resource load_http(const std::string& url) {
    Resource r;
    r.final_url = url;
    std::wstring wurl = utf8_to_utf16(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t scheme[16] = {}, host[256] = {}, path[4096] = {}, extra[2048] = {};
    uc.lpszScheme = scheme; uc.dwSchemeLength = 16;
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 4096;
    uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = 2048;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
        r.error = "Invalid URL: " + url;
        return r;
    }
    bool https = uc.nScheme == INTERNET_SCHEME_HTTPS;
    HINTERNET session = shared_session();
    if (!session) {
        r.error = "WinHttpOpen failed (" + std::to_string(GetLastError()) + ")";
        return r;
    }
    HINTERNET connect = shared_connect(session, host, uc.nPort);
    if (!connect) {
        r.error = "WinHttpConnect failed (" + std::to_string(GetLastError()) + ")";
        return r;
    }
    std::wstring obj = std::wstring(path) + extra;
    if (obj.empty()) obj = L"/";
    HINTERNET request = WinHttpOpenRequest(connect, L"GET", obj.c_str(), nullptr, WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES, https ? WINHTTP_FLAG_SECURE : 0);
    if (!request) {
        r.error = "WinHttpOpenRequest failed (" + std::to_string(GetLastError()) + ")";
        return r;
    }
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));

    // Let WinHTTP negotiate and transparently decompress gzip/deflate bodies.
    DWORD decompression = WINHTTP_DECOMPRESSION_FLAG_ALL;
    bool can_decompress = WinHttpSetOption(request, WINHTTP_OPTION_DECOMPRESSION, &decompression,
                                           sizeof(decompression)) != FALSE;
    if (can_decompress) {
        WinHttpAddRequestHeaders(request,
                                 L"Accept: text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8\r\n"
                                 L"Accept-Language: en-US,en;q=0.9\r\n"
                                 L"Accept-Encoding: gzip, deflate\r\n",
                                 (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);
    } else {
        WinHttpAddRequestHeaders(request,
                                 L"Accept: text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8\r\n"
                                 L"Accept-Language: en-US,en;q=0.9\r\n",
                                 (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);
    }
    if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, nullptr)) {
        r.error = "Request failed (" + std::to_string(GetLastError()) + ") for " + url;
        WinHttpCloseHandle(request);
        return r;
    }
    DWORD status = 0, len = sizeof(status);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &status, &len, WINHTTP_NO_HEADER_INDEX);
    r.status = (int)status;
    {
        wchar_t ct[1024] = {};
        DWORD ctlen = sizeof(ct);
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_TYPE, WINHTTP_HEADER_NAME_BY_INDEX, ct, &ctlen,
                                WINHTTP_NO_HEADER_INDEX)) {
            std::string raw = utf16_to_utf8(std::wstring_view(ct, ctlen / sizeof(wchar_t)));
            while (!raw.empty() && raw.back() == '\0') raw.pop_back();
            parse_content_type(raw, &r.content_type, &r.charset);
        }
        wchar_t final_url[4096] = {};
        DWORD fulen = sizeof(final_url);
        if (WinHttpQueryOption(request, WINHTTP_OPTION_URL, final_url, &fulen)) {
            r.final_url = utf16_to_utf8(final_url);
        }
    }
    {
        DWORD expected = 0;
        DWORD elen = sizeof(expected);
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &expected, &elen, WINHTTP_NO_HEADER_INDEX)) {
            if (expected > 0 && expected < 32u * 1024 * 1024) r.bytes.reserve((size_t)expected);
        }
    }
    constexpr size_t kMaxBytes = 64u * 1024 * 1024;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(request, &avail) || avail == 0) break;
        if (r.bytes.size() >= kMaxBytes) break;
        size_t want = std::min<size_t>(avail, std::min<size_t>(256u * 1024, kMaxBytes - r.bytes.size()));
        size_t old = r.bytes.size();
        r.bytes.resize(old + want);
        DWORD got = 0;
        if (!WinHttpReadData(request, r.bytes.data() + old, (DWORD)want, &got) || got == 0) {
            r.bytes.resize(old);
            break;
        }
        r.bytes.resize(old + got);
    }
    WinHttpCloseHandle(request);
    r.ok = r.status >= 200 && r.status < 400;
    if (!r.ok) r.error = "HTTP status " + std::to_string(r.status);
    if (r.content_type.empty()) r.content_type = guess_media_type(r.final_url);
    return r;
}

Resource load_resource(std::string_view url) {
    std::string u = trim(url);
    if (u.empty()) {
        Resource r;
        r.error = "Empty URL";
        return r;
    }
    if (is_http_url(u)) return load_http(u);
    if (starts_with_ci(u, "about:blank")) {
        Resource r;
        r.ok = true; r.status = 200; r.final_url = "about:blank"; r.content_type = "text/html";
        return r;
    }
    if (is_file_url(u)) {
        std::string path = file_url_to_path(u);
        return load_file(path, u);
    }
    return load_file(u, path_to_file_url(u));
}

} // namespace swv
