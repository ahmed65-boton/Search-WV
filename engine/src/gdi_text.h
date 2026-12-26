#pragma once

#include <windows.h>

#include <string>
#include <string_view>
#include <unordered_map>

namespace swv {

struct FontMetrics {
    float ascent = 0;
    float descent = 0;
    float height = 0;
};

// GDI-backed text measurement and font cache. One instance per thread.
class GdiText {
public:
    GdiText();
    ~GdiText();
    GdiText(const GdiText&) = delete;
    GdiText& operator=(const GdiText&) = delete;

    static float quantize_px(float px);
    static std::wstring resolve_family(const std::string& css_family);

    HFONT font_for(const std::string& family, float px, int weight, bool italic);
    FontMetrics metrics(const std::string& family, float px, int weight, bool italic);
    float measure(std::string_view utf8, const std::string& family, float px, int weight, bool italic);
    float measure_utf16(const std::wstring& text, const std::string& family, float px, int weight, bool italic);

private:
    HDC dc_ = nullptr;
    std::unordered_map<std::wstring, HFONT> fonts_;
    std::unordered_map<std::wstring, FontMetrics> metric_cache_;
};

} // namespace swv
