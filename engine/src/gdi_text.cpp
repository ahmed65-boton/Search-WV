#include "gdi_text.h"

#include "util.h"

#include <algorithm>
#include <cmath>
#include <cwctype>

namespace swv {

GdiText::GdiText() {
    dc_ = CreateCompatibleDC(nullptr);
}

GdiText::~GdiText() {
    for (auto& kv : fonts_) {
        if (kv.second) DeleteObject(kv.second);
    }
    fonts_.clear();
    if (dc_) DeleteDC(dc_);
}

float GdiText::quantize_px(float px) {
    if (!(px > 0)) return 1.f;
    float q = std::floor(px * 4.f + 0.5f) / 4.f; // quarter-pixel steps
    return q < 1.f ? 1.f : q;
}

static std::wstring lower_w(std::wstring s) {
    for (wchar_t& c : s) c = (wchar_t)std::towlower(c);
    return s;
}

std::wstring GdiText::resolve_family(const std::string& css_family) {
    // Extract the first family from the comma-separated list.
    std::string first;
    {
        char quote = 0;
        for (size_t i = 0; i < css_family.size(); ++i) {
            char c = css_family[i];
            if (quote) {
                if (c == quote) { quote = 0; continue; }
                first.push_back(c);
                continue;
            }
            if (c == '"' || c == '\'') { quote = c; continue; }
            if (c == ',') break;
            first.push_back(c);
        }
        first = trim(first);
    }
    std::string fam = ascii_lower(first);
    if (fam.empty() || fam == "sans-serif" || fam == "system-ui" || fam == "ui-sans-serif" ||
        fam == "ui-rounded" || fam == "-apple-system" || fam == "blinkmacsystemfont" || fam == "cursive" ||
        fam == "fantasy" || fam == "ui-serif") {
        return L"Segoe UI";
    }
    if (fam == "serif") return L"Times New Roman";
    if (fam == "monospace" || fam == "ui-monospace") return L"Consolas";
    if (fam == "arial") return L"Arial";
    if (fam == "helvetica") return L"Arial";
    // Check whether the requested family exists; otherwise fall back to Segoe UI.
    {
        std::wstring w = utf8_to_utf16(first);
        HDC dc = CreateCompatibleDC(nullptr);
        LOGFONTW lf{};
        lf.lfCharSet = DEFAULT_CHARSET;
        wcsncpy_s(lf.lfFaceName, w.c_str(), _TRUNCATE);
        HFONT f = CreateFontIndirectW(&lf);
        HGDIOBJ old = SelectObject(dc, f);
        wchar_t got[LF_FACESIZE] = {};
        GetTextFaceW(dc, LF_FACESIZE, got);
        SelectObject(dc, old);
        DeleteObject(f);
        DeleteDC(dc);
        if (_wcsicmp(got, w.c_str()) == 0) return w;
    }
    return L"Segoe UI";
}

HFONT GdiText::font_for(const std::string& family, float px, int weight, bool italic) {
    if (!dc_) dc_ = CreateCompatibleDC(nullptr);
    float q = quantize_px(px);
    std::wstring wfam = resolve_family(family);
    std::wstring key = wfam + L"|" + std::to_wstring((int)std::lround(q * 4)) + L"|" +
                       std::to_wstring(weight) + L"|" + (italic ? L"1" : L"0");
    auto it = fonts_.find(key);
    if (it != fonts_.end()) return it->second;
    LOGFONTW lf{};
    lf.lfHeight = -(LONG)std::lround(q);
    lf.lfWeight = weight >= 600 ? FW_BOLD : (weight <= 300 ? FW_LIGHT : FW_NORMAL);
    lf.lfItalic = italic ? TRUE : FALSE;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfOutPrecision = OUT_DEFAULT_PRECIS;
    lf.lfClipPrecision = CLIP_DEFAULT_PRECIS;
    lf.lfQuality = CLEARTYPE_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
    wcsncpy_s(lf.lfFaceName, wfam.c_str(), _TRUNCATE);
    HFONT f = CreateFontIndirectW(&lf);
    fonts_[key] = f;
    return f;
}

FontMetrics GdiText::metrics(const std::string& family, float px, int weight, bool italic) {
    if (!dc_) dc_ = CreateCompatibleDC(nullptr);
    float q = quantize_px(px);
    std::wstring wfam = resolve_family(family);
    std::wstring key = wfam + L"|" + std::to_wstring((int)std::lround(q * 4)) + L"|" +
                       std::to_wstring(weight) + L"|" + (italic ? L"1" : L"0");
    auto it = metric_cache_.find(key);
    if (it != metric_cache_.end()) return it->second;
    FontMetrics fm;
    HFONT f = font_for(family, px, weight, italic);
    if (f && dc_) {
        HGDIOBJ old = SelectObject(dc_, f);
        TEXTMETRICW tm{};
        if (GetTextMetricsW(dc_, &tm)) {
            fm.ascent = (float)tm.tmAscent;
            fm.descent = (float)(tm.tmDescent + tm.tmExternalLeading);
            fm.height = (float)tm.tmHeight + (float)tm.tmExternalLeading;
        }
        SelectObject(dc_, old);
    }
    if (fm.height <= 0) {
        fm.ascent = q * 0.8f;
        fm.descent = q * 0.2f;
        fm.height = q;
    }
    metric_cache_[key] = fm;
    return fm;
}

float GdiText::measure_utf16(const std::wstring& text, const std::string& family, float px, int weight, bool italic) {
    if (text.empty()) return 0.f;
    if (!dc_) dc_ = CreateCompatibleDC(nullptr);
    HFONT f = font_for(family, px, weight, italic);
    if (!f || !dc_) return 0.f;
    HGDIOBJ old = SelectObject(dc_, f);
    SIZE sz{};
    GetTextExtentPoint32W(dc_, text.data(), (int)text.size(), &sz);
    SelectObject(dc_, old);
    return (float)sz.cx;
}

float GdiText::measure(std::string_view utf8, const std::string& family, float px, int weight, bool italic) {
    if (utf8.empty()) return 0.f;
    return measure_utf16(utf8_to_utf16(utf8), family, px, weight, italic);
}

} // namespace swv
