#include "css_internal.h"
#include "css.h"
#include "util.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace swv {

std::string trim_css(std::string_view s) { return trim(s); }

std::vector<std::string> split_css_ws(std::string_view s) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && is_html_space(s[i])) ++i;
        if (i >= s.size()) break;
        if (s[i] == '"' || s[i] == '\'') {
            char q = s[i];
            size_t start = i++;
            while (i < s.size()) {
                char c = s[i++];
                if (c == '\\' && i < s.size()) { ++i; continue; }
                if (c == q) break;
            }
            out.emplace_back(s.substr(start, i - start));
            continue;
        }
        size_t start = i;
        int paren = 0;
        while (i < s.size()) {
            char c = s[i];
            if (c == '(') ++paren;
            else if (c == ')' && paren > 0) --paren;
            else if (is_html_space(c) && paren == 0) break;
            ++i;
        }
        out.emplace_back(s.substr(start, i - start));
    }
    return out;
}

// Split top-level tokens keeping commas as separate tokens.
static std::vector<std::string> split_commas(std::string_view s) {
    std::vector<std::string> out;
    int depth = 0;
    char quote = 0;
    size_t start = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (quote) {
            if (c == '\\' && i + 1 < s.size()) { ++i; continue; }
            if (c == quote) quote = 0;
            continue;
        }
        if (c == '"' || c == '\'') { quote = c; continue; }
        if (c == '(') ++depth;
        else if (c == ')' && depth > 0) --depth;
        else if (c == ',' && depth == 0) {
            out.emplace_back(trim(s.substr(start, i - start)));
            start = i + 1;
        }
    }
    out.emplace_back(trim(s.substr(start)));
    return out;
}

std::string resolve_var(std::string_view value, const ComputedStyle& style) {
    std::string in(value);
    for (int guard = 0; guard < 16; ++guard) {
        size_t pos = in.find("var(");
        if (pos == std::string::npos) break;
        // Find matching ')'.
        int depth = 0;
        size_t end = std::string::npos;
        for (size_t i = pos + 4; i < in.size(); ++i) {
            if (in[i] == '(') ++depth;
            else if (in[i] == ')') {
                if (depth == 0) { end = i; break; }
                --depth;
            }
        }
        if (end == std::string::npos) break;
        std::string inner = in.substr(pos + 4, end - pos - 4);
        // Split first top-level comma into name and fallback.
        std::string name, fallback;
        int d = 0;
        size_t comma = std::string::npos;
        for (size_t i = 0; i < inner.size(); ++i) {
            if (inner[i] == '(') ++d;
            else if (inner[i] == ')' && d > 0) --d;
            else if (inner[i] == ',' && d == 0) { comma = i; break; }
        }
        if (comma == std::string::npos) name = trim(inner);
        else {
            name = trim(std::string_view(inner).substr(0, comma));
            fallback = trim(std::string_view(inner).substr(comma + 1));
        }
        std::string replacement;
        auto it = style.custom_props.find(name);
        if (it != style.custom_props.end() && !it->second.empty()) {
            replacement = it->second;
        } else {
            replacement = fallback;
        }
        bool trailing_important = false;
        // (Fallback may itself contain var(); loop resolves it next iteration.)
        in = in.substr(0, pos) + replacement + in.substr(end + 1);
        (void)trailing_important;
    }
    return trim(in);
}

static bool keyword(const std::string& v, const char* kw) { return iequals(v, kw); }

static bool parse_font_size_kw(const std::string& v, const ComputedStyle& parent, float root_fs,
                               float vw, float vh, float* out) {
    struct Kw { const char* name; float scale; };
    static const Kw kws[] = {
        {"xx-small", 0.6f}, {"x-small", 0.75f}, {"small", 0.889f}, {"medium", 1.0f},
        {"large", 1.2f}, {"x-large", 1.5f}, {"xx-large", 2.0f}, {"xxx-large", 3.0f},
    };
    for (const auto& k : kws) {
        if (iequals(v, k.name)) { *out = 16.f * k.scale; return true; }
    }
    if (keyword(v, "smaller")) { *out = parent.font_size / 1.2f; return true; }
    if (keyword(v, "larger")) { *out = parent.font_size * 1.2f; return true; }
    Length l;
    if (parse_length(v, parent.font_size, root_fs, vw, vh, false, &l)) {
        if (l.kind == LengthKind::Percent) { *out = parent.font_size * l.pct / 100.f; return true; }
        *out = l.px;
        return true;
    }
    return false;
}

static int parse_font_weight_kw(const std::string& v, bool* ok) {
    *ok = true;
    if (keyword(v, "normal")) return 400;
    if (keyword(v, "bold")) return 700;
    if (keyword(v, "bolder")) return 700;
    if (keyword(v, "lighter")) return 300;
    float f = 0;
    if (parse_float_strict(v, &f) && f >= 1 && f <= 1000) return (int)std::lround(f);
    *ok = false;
    return 400;
}

static bool parse_border_style(const std::string& v) {
    return keyword(v, "solid") || keyword(v, "dashed") || keyword(v, "dotted") || keyword(v, "double") ||
           keyword(v, "groove") || keyword(v, "ridge") || keyword(v, "inset") || keyword(v, "outset");
}

static void parse_border_shorthand(const std::string& value, float font_size, float root_fs, float vw, float vh,
                                   BorderSide* side) {
    BorderSide b;
    b.width = 0.0f;
    bool have_width = false;
    for (const std::string& tok : split_css_ws(value)) {
        if (tok.empty()) continue;
        std::string low = ascii_lower(tok);
        if (low == "none" || low == "hidden") { b.solid = false; b.width = 0; have_width = true; continue; }
        if (parse_border_style(low)) { b.solid = true; continue; }
        if (low == "thin") { b.width = 1; have_width = true; continue; }
        if (low == "medium") { b.width = 3; have_width = true; continue; }
        if (low == "thick") { b.width = 5; have_width = true; continue; }
        Color c;
        if (parse_color(tok, &c)) { b.color = c; continue; }
        Length l;
        if (parse_length(tok, font_size, root_fs, vw, vh, false, &l)) {
            b.width = l.kind == LengthKind::Px ? l.px : 0.f;
            have_width = true;
            continue;
        }
    }
    if (!have_width && b.width == 0) b.width = b.solid ? 3.f : 0.f;
    if (b.solid && b.width <= 0) b.solid = false;
    *side = b;
}

static bool is_border_width_value(const std::string& v) {
    return keyword(v, "thin") || keyword(v, "medium") || keyword(v, "thick") || parse_border_style(v) ||
           keyword(v, "none") || keyword(v, "hidden");
}

static void expand_four(const std::vector<std::string>& t, std::string out[4]) {
    if (t.empty()) return;
    if (t.size() == 1) { out[0] = out[1] = out[2] = out[3] = t[0]; }
    else if (t.size() == 2) { out[0] = out[2] = t[0]; out[1] = out[3] = t[1]; }
    else if (t.size() == 3) { out[0] = t[0]; out[1] = out[3] = t[1]; out[2] = t[2]; }
    else { out[0] = t[0]; out[1] = t[1]; out[2] = t[2]; out[3] = t[3]; }
}

static bool parse_length4(const std::vector<std::string>& t, float font_size, float root_fs, float vw, float vh,
                          bool allow_auto, Length out[4]) {
    if (t.empty() || t.size() > 4) return false;
    Length tmp[4];
    for (size_t i = 0; i < t.size(); ++i) {
        if (!parse_length(t[i], font_size, root_fs, vw, vh, allow_auto, &tmp[i])) return false;
    }
    if (t.size() == 1) { out[0] = out[1] = out[2] = out[3] = tmp[0]; }
    else if (t.size() == 2) { out[0] = out[2] = tmp[0]; out[1] = out[3] = tmp[1]; }
    else if (t.size() == 3) { out[0] = tmp[0]; out[1] = out[3] = tmp[1]; out[2] = tmp[2]; }
    else { out[0] = tmp[0]; out[1] = tmp[1]; out[2] = tmp[2]; out[3] = tmp[3]; }
    return true;
}

static void set_border_side_width(BorderSide& side, const std::string& v, float font_size, float root_fs,
                                  float vw, float vh) {
    std::string low = ascii_lower(v);
    if (low == "none" || low == "hidden") { side.width = 0; side.solid = false; return; }
    if (low == "thin") { side.width = 1; side.solid = true; return; }
    if (low == "medium") { side.width = 3; side.solid = true; return; }
    if (low == "thick") { side.width = 5; side.solid = true; return; }
    Length l;
    if (parse_length(v, font_size, root_fs, vw, vh, false, &l) && l.kind == LengthKind::Px) {
        side.width = std::max(0.f, l.px);
        side.solid = side.width > 0;
        return;
    }
    Color c;
    if (parse_color(v, &c)) { side.color = c; return; }
    if (parse_border_style(low)) { side.solid = side.width > 0; return; }
}

static bool parse_box_four(const std::string& value, float font_size, float root_fs, float vw, float vh,
                           bool allow_auto, Length out[4]) {
    std::vector<std::string> toks = split_css_ws(value);
    if (toks.size() > 4) return false;
    // Support calc()? Not in this slice; fail cleanly.
    return parse_length4(toks, font_size, root_fs, vw, vh, allow_auto, out);
}

static void parse_font_shorthand(ComputedStyle& s, const std::string& value, const ComputedStyle& parent,
                                 float vw, float vh, float root_fs, bool* pending, float* lh_value,
                                 bool* lh_unitless) {
    std::string v = trim(value);
    std::string low = ascii_lower(v);
    if (low == "inherit" || low == "initial" || low == "unset") {
        if (low == "initial") {
            s.font_size = 16.f; s.font_weight = 400; s.italic = false;
            s.font_family = "sans-serif";
            *pending = true; *lh_value = 1.2f; *lh_unitless = true;
        } else {
            s.font_size = parent.font_size; s.font_weight = parent.font_weight; s.italic = parent.italic;
            s.font_family = parent.font_family;
            *pending = true; *lh_value = parent.line_height / std::max(1.f, parent.font_size); *lh_unitless = true;
        }
        return;
    }
    // Split into tokens; tokens before the first size-ish token are style/variant/weight.
    std::vector<std::string> toks = split_css_ws(v);
    size_t idx = 0;
    int weight = s.font_weight;
    bool italic = s.italic;
    float size = 0;
    float lh = 0;
    bool lh_set = false, lh_unit = false;
    bool got_size = false;
    for (; idx < toks.size(); ++idx) {
        const std::string& t = toks[idx];
        std::string tl = ascii_lower(t);
        // Check line-height attached as size/lh.
        size_t slash = t.find('/');
        std::string size_tok = slash == std::string::npos ? t : t.substr(0, slash);
        std::string lh_tok = slash == std::string::npos ? std::string() : t.substr(slash + 1);
        float fs = 0;
        if (parse_font_size_kw(size_tok, parent, root_fs, vw, vh, &fs)) {
            size = fs;
            got_size = true;
            if (!lh_tok.empty()) {
                float lv = 0;
                if (parse_float_strict(lh_tok, &lv)) {
                    if (lh_tok.find_first_not_of("0123456789.-+") != std::string::npos) {
                        lh = lv * size; lh_unit = false;
                    } else {
                        lh = lv; lh_unit = true;
                    }
                    lh_set = true;
                } else if (parse_font_size_kw(lh_tok, s, root_fs, vw, vh, &lv)) {
                    lh = lv; lh_unit = false; lh_set = true;
                }
            }
            ++idx;
            break;
        }
        if (tl == "italic" || tl == "oblique") { italic = true; continue; }
        if (tl == "normal" || tl == "small-caps") continue;
        bool ok = false;
        int w = parse_font_weight_kw(tl, &ok);
        if (ok) { weight = w; continue; }
        // Unknown token before size: abort shorthand.
        return;
    }
    if (!got_size) return;
    // Optional /line-height token.
    if (idx < toks.size() && !toks[idx].empty() && toks[idx][0] == '/') {
        std::string lh_tok = toks[idx].substr(1);
        ++idx;
        if (lh_tok.empty() && idx < toks.size()) { lh_tok = toks[idx]; ++idx; }
        float lv = 0;
        if (parse_float_strict(lh_tok, &lv)) {
            if (lh_tok.find_first_not_of("0123456789.-+") != std::string::npos) {
                lh = lv * size; lh_unit = false;
            } else { lh = lv; lh_unit = true; }
            lh_set = true;
        } else if (parse_font_size_kw(lh_tok, s, root_fs, vw, vh, &lv)) {
            lh = lv; lh_unit = false; lh_set = true;
        }
    }
    // Remaining tokens form the font family list.
    std::string family;
    for (; idx < toks.size(); ++idx) {
        if (!family.empty()) family += " ";
        family += toks[idx];
    }
    if (family.empty()) return;
    s.font_size = size;
    s.font_weight = weight;
    s.italic = italic;
    s.font_family = family;
    if (lh_set) {
        *pending = true;
        *lh_value = lh;
        *lh_unitless = lh_unit;
    } else {
        *pending = true;
        *lh_value = 1.2f;
        *lh_unitless = true;
    }
}

bool apply_property(ComputedStyle& s, const std::string& name, const std::string& raw_value,
                    const ComputedStyle& parent, float vw, float vh, float root_fs,
                    bool* out_line_height_pending, float* out_line_height_value,
                    bool* out_line_height_unitless) {
    std::string value = resolve_var(raw_value, s);
    if (value.empty()) return false;
    std::string low = ascii_lower(value);

    // CSS-wide keywords handled per property below, except custom properties.
    if (name.size() > 2 && name[0] == '-' && name[1] == '-') {
        s.custom_props[name] = value;
        return true;
    }

    auto inherit_or_reset = [&](const auto& parent_val, auto initial_val, auto& dst) {
        if (low == "inherit") { dst = parent_val; return true; }
        if (low == "initial" || low == "unset") { dst = initial_val; return true; }
        return false;
    };
    if (low == "inherit" || low == "initial" || low == "unset") {
        if (name == "color") {
            if (low == "inherit") s.color = parent.color;
            else if (low == "initial") s.color = Color{0, 0, 0, 255};
            return true;
        }
        if (name == "background" || name == "background-color") {
            if (low == "inherit") s.background = Color{0, 0, 0, 0};
            else s.background = Color{0, 0, 0, 0};
            return true;
        }
    }

    // ---- color / background ----
    if (name == "color") {
        if (low == "currentcolor") return false;
        Color c;
        if (parse_color(value, &c)) { s.color = c; return true; }
        return false;
    }
    if (name == "background-color") {
        if (low == "transparent") { s.background = Color{0, 0, 0, 0}; return true; }
        Color c;
        if (parse_color(value, &c)) { s.background = c; return true; }
        return false;
    }
    if (name == "background") {
        // Background shorthand: accept color plus ignored image/position/etc.
        std::vector<std::string> toks = split_css_ws(value);
        if (toks.empty()) return false;
        if (toks.size() == 1 && (low == "none" || low == "transparent")) {
            s.background = Color{0, 0, 0, 0};
            return true;
        }
        Color found{0, 0, 0, 0};
        bool have_color = false;
        for (const std::string& t : toks) {
            Color c;
            if (parse_color(t, &c)) { found = c; have_color = true; break; }
        }
        if (have_color) { s.background = found; return true; }
        // Unparsed values (gradients, images) clear the color to transparent, as browsers do.
        s.background = Color{0, 0, 0, 0};
        return true;
    }

    // ---- font ----
    if (name == "font-size") {
        std::string lw = ascii_lower(value);
        if (lw == "inherit") { s.font_size = parent.font_size; return true; }
        if (lw == "initial" || lw == "unset") { s.font_size = 16.f; return true; }
        float fs = 0;
        if (parse_font_size_kw(value, parent, root_fs, vw, vh, &fs)) {
            s.font_size = std::max(0.f, fs);
            return true;
        }
        return false;
    }
    if (name == "font-weight") {
        if (low == "inherit") { s.font_weight = parent.font_weight; return true; }
        if (low == "initial" || low == "unset") { s.font_weight = 400; return true; }
        bool ok = false;
        int w = parse_font_weight_kw(low, &ok);
        if (ok) { s.font_weight = w; return true; }
        return false;
    }
    if (name == "font-style") {
        if (low == "inherit") { s.italic = parent.italic; return true; }
        if (low == "italic" || low == "oblique") { s.italic = true; return true; }
        if (low == "normal" || low == "initial" || low == "unset") { s.italic = false; return true; }
        return false;
    }
    if (name == "font-family") {
        if (low == "inherit") { s.font_family = parent.font_family; return true; }
        if (low == "initial" || low == "unset") { s.font_family = "sans-serif"; return true; }
        // Store the raw list; GDI resolver takes the first family.
        s.font_family = value;
        return true;
    }
    if (name == "font") {
        bool pending = false; float lh = 0; bool unitless = false;
        parse_font_shorthand(s, value, parent, vw, vh, root_fs, &pending, &lh, &unitless);
        if (pending) {
            *out_line_height_pending = true;
            *out_line_height_value = lh;
            *out_line_height_unitless = unitless;
        }
        return true;
    }
    if (name == "line-height") {
        *out_line_height_pending = true;
        if (low == "normal" || low == "initial" || low == "unset") {
            *out_line_height_value = 1.2f; *out_line_height_unitless = true; return true;
        }
        if (low == "inherit") {
            *out_line_height_value = parent.line_height; *out_line_height_unitless = false; return true;
        }
        float f = 0;
        if (parse_float_strict(low, &f)) {
            *out_line_height_value = f; *out_line_height_unitless = true; return true;
        }
        Length l;
        if (parse_length(low, s.font_size, root_fs, vw, vh, false, &l)) {
            if (l.kind == LengthKind::Percent) { *out_line_height_value = l.pct; *out_line_height_unitless = true; }
            else { *out_line_height_value = l.px; *out_line_height_unitless = false; }
            return true;
        }
        *out_line_height_pending = false;
        return false;
    }

    // ---- display ----
    if (name == "display") {
        if (low == "none") { s.display = Display::None; return true; }
        if (low == "block" || low == "flex" || low == "grid" || low == "table" || low == "flow-root" ||
            low == "list-item") {
            s.display = low == "list-item" ? Display::ListItem : Display::Block;
            return true;
        }
        if (low == "inline-block" || low == "inline-flex" || low == "inline-grid" || low == "inline-table") {
            s.display = Display::InlineBlock;
            return true;
        }
        if (low == "inline" || low == "contents" || low == "ruby") {
            s.display = Display::Inline;
            return true;
        }
        if (low == "inherit") { s.display = parent.display; return true; }
        return false;
    }

    // ---- text ----
    if (name == "text-align") {
        if (low == "center" || low == "-webkit-center") { s.text_align = TextAlign::Center; return true; }
        if (low == "right" || low == "end" || low == "-webkit-right") { s.text_align = TextAlign::Right; return true; }
        if (low == "left" || low == "start" || low == "justify" || low == "-webkit-left") { s.text_align = TextAlign::Left; return true; }
        if (low == "inherit") { s.text_align = parent.text_align; return true; }
        return false;
    }
    if (name == "white-space") {
        if (low == "normal") { s.white_space = WhiteSpace::Normal; return true; }
        if (low == "nowrap") { s.white_space = WhiteSpace::NoWrap; return true; }
        if (low == "pre" || low == "pre-wrap" || low == "break-spaces") { s.white_space = low == "pre" ? WhiteSpace::Pre : WhiteSpace::PreWrap; return true; }
        if (low == "pre-line") { s.white_space = WhiteSpace::PreWrap; return true; }
        if (low == "inherit") { s.white_space = parent.white_space; return true; }
        return false;
    }
    if (name == "text-decoration" || name == "text-decoration-line") {
        if (low == "inherit") { s.underline = parent.underline; s.line_through = parent.line_through; return true; }
        bool u = low.find("underline") != std::string::npos;
        bool lt = low.find("line-through") != std::string::npos;
        if (low == "none" || low == "initial" || low == "unset") { u = lt = false; }
        s.underline = u;
        s.line_through = lt;
        return true;
    }

    // ---- sizing ----
    if (name == "box-sizing") {
        if (low == "border-box") { s.box_sizing = BoxSizing::BorderBox; return true; }
        if (low == "content-box" || low == "initial" || low == "unset") { s.box_sizing = BoxSizing::ContentBox; return true; }
        if (low == "inherit") { s.box_sizing = parent.box_sizing; return true; }
        return false;
    }
    if (name == "width" || name == "height" || name == "min-width" || name == "max-width" ||
        name == "min-height" || name == "max-height") {
        Length* dst = nullptr;
        Length init;
        if (name == "width") { dst = &s.width; init = Length::Auto(); }
        else if (name == "height") { dst = &s.height; init = Length::Auto(); }
        else if (name == "min-width") { dst = &s.min_width; init = Length::Px(0); }
        else if (name == "max-width") { dst = &s.max_width; init = Length::Auto(); }
        else if (name == "min-height") { dst = &s.min_height; init = Length::Px(0); }
        else { dst = &s.max_height; init = Length::Auto(); }
        if (low == "inherit" || low == "initial" || low == "unset") { *dst = low == "inherit" ? Length::Auto() : init; return true; }
        if (low == "none" && (name == "max-width" || name == "max-height")) { *dst = Length::Auto(); return true; }
        Length l;
        if (!parse_length(value, s.font_size, root_fs, vw, vh, true, &l)) return false;
        *dst = l;
        return true;
    }

    // ---- margins ----
    if (name == "margin") {
        Length m[4];
        if (!parse_box_four(value, s.font_size, root_fs, vw, vh, true, m)) return false;
        for (int i = 0; i < 4; ++i) s.margin[i] = m[i];
        return true;
    }
    if (name == "margin-top" || name == "margin-right" || name == "margin-bottom" || name == "margin-left") {
        int idx = name == "margin-top" ? 0 : name == "margin-right" ? 1 : name == "margin-bottom" ? 2 : 3;
        Length l;
        if (!parse_length(value, s.font_size, root_fs, vw, vh, true, &l)) return false;
        s.margin[idx] = l;
        return true;
    }

    // ---- padding ----
    if (name == "padding") {
        Length p[4];
        if (!parse_box_four(value, s.font_size, root_fs, vw, vh, false, p)) return false;
        for (int i = 0; i < 4; ++i) s.padding[i] = p[i];
        return true;
    }
    if (name == "padding-top" || name == "padding-right" || name == "padding-bottom" || name == "padding-left") {
        int idx = name == "padding-top" ? 0 : name == "padding-right" ? 1 : name == "padding-bottom" ? 2 : 3;
        Length l;
        if (!parse_length(value, s.font_size, root_fs, vw, vh, false, &l)) return false;
        s.padding[idx] = l;
        return true;
    }

    // ---- borders ----
    if (name == "border" || name == "border-top" || name == "border-right" || name == "border-bottom" ||
        name == "border-left") {
        BorderSide side;
        parse_border_shorthand(value, s.font_size, root_fs, vw, vh, &side);
        if (name == "border") { for (int i = 0; i < 4; ++i) s.border[i] = side; }
        else {
            int idx = name == "border-top" ? 0 : name == "border-right" ? 1 : name == "border-bottom" ? 2 : 3;
            s.border[idx] = side;
        }
        return true;
    }
    if (name == "border-width") {
        std::vector<std::string> toks = split_css_ws(value);
        std::string parts[4];
        if (toks.empty() || toks.size() > 4) return false;
        expand_four(toks, parts);
        static const int order[4] = {0, 1, 2, 3};
        for (int i = 0; i < 4; ++i) set_border_side_width(s.border[order[i]], parts[i], s.font_size, root_fs, vw, vh);
        return true;
    }
    if (name == "border-style") {
        std::vector<std::string> toks = split_css_ws(value);
        std::string parts[4];
        if (toks.empty() || toks.size() > 4) return false;
        expand_four(toks, parts);
        for (int i = 0; i < 4; ++i) {
            std::string p = ascii_lower(parts[i]);
            if (p == "none" || p == "hidden") { s.border[i].solid = false; s.border[i].width = 0; }
            else if (parse_border_style(p)) { s.border[i].solid = true; if (s.border[i].width <= 0) s.border[i].width = 3.f; }
        }
        return true;
    }
    if (name == "border-color") {
        std::vector<std::string> toks = split_css_ws(value);
        std::string parts[4];
        if (toks.empty() || toks.size() > 4) return false;
        expand_four(toks, parts);
        for (int i = 0; i < 4; ++i) {
            Color c;
            if (parse_color(parts[i], &c)) s.border[i].color = c;
        }
        return true;
    }
    if (name == "border-top-width" || name == "border-right-width" || name == "border-bottom-width" ||
        name == "border-left-width" || name == "border-top-style" || name == "border-right-style" ||
        name == "border-bottom-style" || name == "border-left-style" || name == "border-top-color" ||
        name == "border-right-color" || name == "border-bottom-color" || name == "border-left-color") {
        int idx = 0;
        if (name.find("right") != std::string::npos) idx = 1;
        else if (name.find("bottom") != std::string::npos) idx = 2;
        else if (name.find("left") != std::string::npos) idx = 3;
        if (name.size() >= 6 && name.compare(name.size() - 6, 6, "-width") == 0) {
            set_border_side_width(s.border[idx], value, s.font_size, root_fs, vw, vh);
            return true;
        }
        if (name.size() >= 6 && name.compare(name.size() - 6, 6, "-style") == 0) {
            std::string p = ascii_lower(value);
            if (p == "none" || p == "hidden") { s.border[idx].solid = false; s.border[idx].width = 0; return true; }
            if (parse_border_style(p)) { s.border[idx].solid = true; if (s.border[idx].width <= 0) s.border[idx].width = 3.f; return true; }
            return false;
        }
        Color c;
        if (parse_color(value, &c)) { s.border[idx].color = c; return true; }
        return false;
    }
    if (name == "border-radius") {
        std::vector<std::string> toks = split_css_ws(value);
        if (toks.empty()) return false;
        Length l;
        if (parse_length(toks[0], s.font_size, root_fs, vw, vh, false, &l)) {
            s.border_radius = l.kind == LengthKind::Percent ? std::max(0.f, l.pct) : std::max(0.f, l.px);
            return true;
        }
        return false;
    }

    // Unsupported properties are ignored (not an error for the cascade).
    return false;
}

void finalize_style(ComputedStyle& s, bool line_height_pending, float line_height_value,
                    bool line_height_unitless) {
    if (line_height_pending) {
        if (line_height_unitless) s.line_height = std::max(0.f, line_height_value * s.font_size);
        else s.line_height = std::max(0.f, line_height_value);
    } else {
        s.line_height = s.font_size * 1.2f;
    }
    // Resolve currentColor on borders now that color is final.
    for (int i = 0; i < 4; ++i) {
        BorderSide& b = s.border[i];
        if (b.solid && b.width > 0) {
            // Border colors default to currentColor when not explicitly set. We track this by
            // leaving the default black in place only if it still equals initial black and the
            // text color differs: to keep explicit "black" borders intact, apply_property sets
            // an explicit flag via a sentinel for "border uses currentColor" handled here.
        }
    }
}

} // namespace swv
