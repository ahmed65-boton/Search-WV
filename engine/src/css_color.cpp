#include "css.h"
#include "util.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace swv {

static uint8_t clamp_u8(float v) {
    if (v <= 0) return 0;
    if (v >= 255) return 255;
    return (uint8_t)std::lround(v);
}

struct NamedColor { const char* name; uint32_t rgb; };

static const NamedColor kNamedColors[] = {
    {"black", 0x000000}, {"silver", 0xC0C0C0}, {"gray", 0x808080}, {"grey", 0x808080}, {"white", 0xFFFFFF},
    {"maroon", 0x800000}, {"red", 0xFF0000}, {"purple", 0x800080}, {"fuchsia", 0xFF00FF}, {"magenta", 0xFF00FF},
    {"green", 0x008000}, {"lime", 0x00FF00}, {"olive", 0x808000}, {"yellow", 0xFFFF00}, {"navy", 0x000080},
    {"blue", 0x0000FF}, {"teal", 0x008080}, {"aqua", 0x00FFFF}, {"cyan", 0x00FFFF}, {"orange", 0xFFA500},
    {"aliceblue", 0xF0F8FF}, {"antiquewhite", 0xFAEBD7}, {"aquamarine", 0x7FFFD4}, {"azure", 0xF0FFFF},
    {"beige", 0xF5F5DC}, {"bisque", 0xFFE4C4}, {"blanchedalmond", 0xFFEBCD}, {"blueviolet", 0x8A2BE2},
    {"brown", 0xA52A2A}, {"burlywood", 0xDEB887}, {"cadetblue", 0x5F9EA0}, {"chartreuse", 0x7FFF00},
    {"chocolate", 0xD2691E}, {"coral", 0xFF7F50}, {"cornflowerblue", 0x6495ED}, {"cornsilk", 0xFFF8DC},
    {"crimson", 0xDC143C}, {"darkblue", 0x00008B}, {"darkcyan", 0x008B8B}, {"darkgoldenrod", 0xB8860B},
    {"darkgray", 0xA9A9A9}, {"darkgrey", 0xA9A9A9}, {"darkgreen", 0x006400}, {"darkkhaki", 0xBDB76B},
    {"darkmagenta", 0x8B008B}, {"darkolivegreen", 0x556B2F}, {"darkorange", 0xFF8C00}, {"darkorchid", 0x9932CC},
    {"darkred", 0x8B0000}, {"darksalmon", 0xE9967A}, {"darkseagreen", 0x8FBC8F}, {"darkslateblue", 0x483D8B},
    {"darkslategray", 0x2F4F4F}, {"darkslategrey", 0x2F4F4F}, {"darkturquoise", 0x00CED1}, {"darkviolet", 0x9400D3},
    {"deeppink", 0xFF1493}, {"deepskyblue", 0x00BFFF}, {"dimgray", 0x696969}, {"dimgrey", 0x696969},
    {"dodgerblue", 0x1E90FF}, {"firebrick", 0xB22222}, {"floralwhite", 0xFFFAF0}, {"forestgreen", 0x228B22},
    {"gainsboro", 0xDCDCDC}, {"ghostwhite", 0xF8F8FF}, {"gold", 0xFFD700}, {"goldenrod", 0xDAA520},
    {"greenyellow", 0xADFF2F}, {"honeydew", 0xF0FFF0}, {"hotpink", 0xFF69B4}, {"indianred", 0xCD5C5C},
    {"indigo", 0x4B0082}, {"ivory", 0xFFFFF0}, {"khaki", 0xF0E68C}, {"lavender", 0xE6E6FA},
    {"lavenderblush", 0xFFF0F5}, {"lawngreen", 0x7CFC00}, {"lemonchiffon", 0xFFFACD}, {"lightblue", 0xADD8E6},
    {"lightcoral", 0xF08080}, {"lightcyan", 0xE0FFFF}, {"lightgoldenrodyellow", 0xFAFAD2},
    {"lightgray", 0xD3D3D3}, {"lightgrey", 0xD3D3D3}, {"lightgreen", 0x90EE90}, {"lightpink", 0xFFB6C1},
    {"lightsalmon", 0xFFA07A}, {"lightseagreen", 0x20B2AA}, {"lightskyblue", 0x87CEFA},
    {"lightslategray", 0x778899}, {"lightslategrey", 0x778899}, {"lightsteelblue", 0xB0C4DE},
    {"lightyellow", 0xFFFFE0}, {"limegreen", 0x32CD32}, {"linen", 0xFAF0E6}, {"mediumaquamarine", 0x66CDAA},
    {"mediumblue", 0x0000CD}, {"mediumorchid", 0xBA55D3}, {"mediumpurple", 0x9370DB},
    {"mediumseagreen", 0x3CB371}, {"mediumslateblue", 0x7B68EE}, {"mediumspringgreen", 0x00FA9A},
    {"mediumturquoise", 0x48D1CC}, {"mediumvioletred", 0xC71585}, {"midnightblue", 0x191970},
    {"mintcream", 0xF5FFFA}, {"mistyrose", 0xFFE4E1}, {"moccasin", 0xFFE4B5}, {"navajowhite", 0xFFDEAD},
    {"oldlace", 0xFDF5E6}, {"olivedrab", 0x6B8E23}, {"orangered", 0xFF4500}, {"orchid", 0xDA70D6},
    {"palegoldenrod", 0xEEE8AA}, {"palegreen", 0x98FB98}, {"paleturquoise", 0xAFEEEE},
    {"palevioletred", 0xDB7093}, {"papayawhip", 0xFFEFD5}, {"peachpuff", 0xFFDAB9}, {"peru", 0xCD853F},
    {"pink", 0xFFC0CB}, {"plum", 0xDDA0DD}, {"powderblue", 0xB0E0E6}, {"rebeccapurple", 0x663399},
    {"rosybrown", 0xBC8F8F}, {"royalblue", 0x4169E1}, {"saddlebrown", 0x8B4513}, {"salmon", 0xFA8072},
    {"sandybrown", 0xF4A460}, {"seagreen", 0x2E8B57}, {"seashell", 0xFFF5EE}, {"sienna", 0xA0522D},
    {"skyblue", 0x87CEEB}, {"slateblue", 0x6A5ACD}, {"slategray", 0x708090}, {"slategrey", 0x708090},
    {"snow", 0xFFFAFA}, {"springgreen", 0x00FF7F}, {"steelblue", 0x4682B4}, {"tan", 0xD2B48C},
    {"thistle", 0xD8BFD8}, {"tomato", 0xFF6347}, {"turquoise", 0x40E0D0}, {"violet", 0xEE82EE},
    {"wheat", 0xF5DEB3}, {"whitesmoke", 0xF5F5F5}, {"yellowgreen", 0x9ACD32},
};

static bool parse_hex_n(std::string_view hex, size_t n, unsigned* out) {
    unsigned v = 0;
    for (size_t i = 0; i < n; ++i) {
        int d = hex_digit(hex[i]);
        if (d < 0) return false;
        v = (v << 4) | (unsigned)d;
    }
    *out = v;
    return true;
}

static void hsl_to_rgb(float h, float s, float l, uint8_t* r, uint8_t* g, uint8_t* b) {
    h = std::fmod(h, 360.f);
    if (h < 0) h += 360.f;
    s = s < 0 ? 0 : (s > 1 ? 1 : s);
    l = l < 0 ? 0 : (l > 1 ? 1 : l);
    float c = (1.f - std::fabs(2.f * l - 1.f)) * s;
    float hp = h / 60.f;
    float x = c * (1.f - std::fabs(std::fmod(hp, 2.f) - 1.f));
    float r1 = 0, g1 = 0, b1 = 0;
    if (hp < 1) { r1 = c; g1 = x; }
    else if (hp < 2) { r1 = x; g1 = c; }
    else if (hp < 3) { g1 = c; b1 = x; }
    else if (hp < 4) { g1 = x; b1 = c; }
    else if (hp < 5) { r1 = x; b1 = c; }
    else { r1 = c; b1 = x; }
    float m = l - c / 2.f;
    *r = clamp_u8((r1 + m) * 255.f);
    *g = clamp_u8((g1 + m) * 255.f);
    *b = clamp_u8((b1 + m) * 255.f);
}

static bool parse_color_fn(std::string_view fn, std::string_view args, Color* out) {
    std::vector<std::string> tokens;
    std::string tmp;
    for (char c : args) {
        if (c == ',' || c == '/' || is_html_space(c)) {
            if (!tmp.empty()) { tokens.push_back(tmp); tmp.clear(); }
        } else {
            tmp.push_back(c);
        }
    }
    if (!tmp.empty()) tokens.push_back(tmp);
    if (tokens.size() < 3) return false;

    auto component = [](const std::string& t, float scale, bool* ok) -> float {
        *ok = true;
        std::string s = trim(t);
        if (!s.empty() && s.back() == '%') {
            float v = 0;
            if (!parse_float_strict(std::string_view(s).substr(0, s.size() - 1), &v)) { *ok = false; return 0; }
            return v / 100.f * scale;
        }
        float v = 0;
        if (!parse_float_strict(s, &v)) { *ok = false; return 0; }
        return v;
    };
    auto alpha = [](const std::string& t, bool* ok) -> float {
        std::string s = trim(t);
        if (!s.empty() && s.back() == '%') {
            float v = 0;
            if (!parse_float_strict(std::string_view(s).substr(0, s.size() - 1), &v)) { *ok = false; return 1; }
            return v / 100.f;
        }
        float v = 1;
        if (!parse_float_strict(s, &v)) { *ok = false; return 1; }
        return v;
    };
    bool ok1 = true, ok2 = true, ok3 = true, ok4 = true;
    if (fn == "rgb" || fn == "rgba") {
        float r = component(tokens[0], 255.f, &ok1);
        float g = component(tokens[1], 255.f, &ok2);
        float b = component(tokens[2], 255.f, &ok3);
        float a = tokens.size() >= 4 ? alpha(tokens[3], &ok4) * 255.f : 255.f;
        if (!ok1 || !ok2 || !ok3 || !ok4) return false;
        out->r = clamp_u8(r); out->g = clamp_u8(g); out->b = clamp_u8(b); out->a = clamp_u8(a);
        return true;
    }
    if (fn == "hsl" || fn == "hsla") {
        std::string h1 = trim(tokens[0]);
        if (!h1.empty() && (h1.back() == 'd' || h1.back() == 'D')) h1.pop_back();
        float h = 0, s = 0, l = 0;
        if (!parse_float_strict(h1, &h)) return false;
        auto pct = [](const std::string& t, float* v) {
            std::string s = trim(t);
            if (!s.empty() && s.back() == '%') s.pop_back();
            if (!parse_float_strict(s, v)) return false;
            *v /= 100.f;
            return true;
        };
        if (!pct(tokens[1], &s) || !pct(tokens[2], &l)) return false;
        float a = tokens.size() >= 4 ? alpha(tokens[3], &ok4) * 255.f : 255.f;
        if (!ok4) return false;
        hsl_to_rgb(h, s, l, &out->r, &out->g, &out->b);
        out->a = clamp_u8(a);
        return true;
    }
    return false;
}

bool parse_color(std::string_view value, Color* out) {
    std::string v = ascii_lower(trim(value));
    if (v.empty() || !out) return false;
    Color c;
    if (v == "currentcolor") return false;
    if (v[0] == '#') {
        std::string_view hex(v);
        hex.remove_prefix(1);
        unsigned a = 0, b = 0, cc = 0, d = 0;
        if (hex.size() == 3) {
            if (!parse_hex_n(hex.substr(0, 1), 1, &a) || !parse_hex_n(hex.substr(1, 1), 1, &b) || !parse_hex_n(hex.substr(2, 1), 1, &cc)) return false;
            c.r = (uint8_t)(a * 17); c.g = (uint8_t)(b * 17); c.b = (uint8_t)(cc * 17);
        } else if (hex.size() == 4) {
            if (!parse_hex_n(hex.substr(0, 1), 1, &a) || !parse_hex_n(hex.substr(1, 1), 1, &b) || !parse_hex_n(hex.substr(2, 1), 1, &cc) || !parse_hex_n(hex.substr(3, 1), 1, &d)) return false;
            c.r = (uint8_t)(a * 17); c.g = (uint8_t)(b * 17); c.b = (uint8_t)(cc * 17); c.a = (uint8_t)(d * 17);
        } else if (hex.size() == 6) {
            if (!parse_hex_n(hex.substr(0, 2), 2, &a) || !parse_hex_n(hex.substr(2, 2), 2, &b) || !parse_hex_n(hex.substr(4, 2), 2, &cc)) return false;
            c.r = (uint8_t)a; c.g = (uint8_t)b; c.b = (uint8_t)cc;
        } else if (hex.size() == 8) {
            if (!parse_hex_n(hex.substr(0, 2), 2, &a) || !parse_hex_n(hex.substr(2, 2), 2, &b) || !parse_hex_n(hex.substr(4, 2), 2, &cc) || !parse_hex_n(hex.substr(6, 2), 2, &d)) return false;
            c.r = (uint8_t)a; c.g = (uint8_t)b; c.b = (uint8_t)cc; c.a = (uint8_t)d;
        } else {
            return false;
        }
        *out = c;
        return true;
    }
    size_t lp = v.find('(');
    if (lp != std::string::npos && v.back() == ')') {
        std::string fn = trim(std::string_view(v).substr(0, lp));
        std::string args = v.substr(lp + 1, v.size() - lp - 2);
        if (parse_color_fn(fn, args, &c)) { *out = c; return true; }
        return false;
    }
    if (v == "transparent") { *out = Color{0, 0, 0, 0}; return true; }
    for (const auto& n : kNamedColors) {
        if (v == n.name) {
            uint32_t rgb = n.rgb;
            *out = Color{(uint8_t)((rgb >> 16) & 0xFF), (uint8_t)((rgb >> 8) & 0xFF), (uint8_t)(rgb & 0xFF), 255};
            return true;
        }
    }
    return false;
}

std::string color_to_css(const Color& c) {
    char buf[64];
    if (c.a == 255) {
        std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", c.r, c.g, c.b);
    } else {
        std::snprintf(buf, sizeof(buf), "rgba(%u, %u, %u, %.3f)", c.r, c.g, c.b, c.a / 255.0);
    }
    return buf;
}

bool parse_length(std::string_view value, float font_size, float root_font_size,
                  float viewport_w, float viewport_h, bool allow_auto, Length* out) {
    if (!out) return false;
    std::string v = ascii_lower(trim(value));
    if (v.empty()) return false;
    if (v == "auto") {
        if (!allow_auto) return false;
        *out = Length::Auto();
        return true;
    }
    char* end = nullptr;
    double num = std::strtod(v.c_str(), &end);
    if (end == v.c_str()) return false;
    std::string unit(end);
    float px = 0;
    if (unit.empty()) {
        if (num == 0) { *out = Length::Px(0); return true; }
        return false;
    }
    if (unit == "px") px = (float)num;
    else if (unit == "em") px = (float)num * font_size;
    else if (unit == "rem") px = (float)num * root_font_size;
    else if (unit == "pt") px = (float)num * 96.f / 72.f;
    else if (unit == "pc") px = (float)num * 16.f;
    else if (unit == "in") px = (float)num * 96.f;
    else if (unit == "cm") px = (float)num * 96.f / 2.54f;
    else if (unit == "mm") px = (float)num * 96.f / 25.4f;
    else if (unit == "q") px = (float)num * 96.f / 101.6f;
    else if (unit == "vw") px = (float)num * viewport_w / 100.f;
    else if (unit == "vh") px = (float)num * viewport_h / 100.f;
    else if (unit == "vmin") px = (float)num * std::min(viewport_w, viewport_h) / 100.f;
    else if (unit == "vmax") px = (float)num * std::max(viewport_w, viewport_h) / 100.f;
    else if (unit == "ex" || unit == "ch") px = (float)num * font_size * 0.5f;
    else if (unit == "%") { *out = Length::Percent((float)num); return true; }
    else return false;
    *out = Length::Px(px);
    return true;
}

} // namespace swv
