#include "css.h"
#include "css_internal.h"
#include "util.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace swv {

namespace {

void skip_comment(std::string_view css, size_t& i) {
    if (i + 1 < css.size() && css[i] == '/' && css[i + 1] == '*') {
        i += 2;
        while (i + 1 < css.size() && !(css[i] == '*' && css[i + 1] == '/')) ++i;
        if (i + 1 < css.size()) i += 2;
    }
}

std::string strip_comments(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    size_t i = 0;
    while (i < text.size()) {
        if (i + 1 < text.size() && text[i] == '/' && text[i + 1] == '*') {
            skip_comment(text, i);
            out.push_back(' ');
            continue;
        }
        char c = text[i];
        if (c == '"' || c == '\'') {
            char q = c;
            out.push_back(c);
            ++i;
            while (i < text.size()) {
                char d = text[i++];
                out.push_back(d);
                if (d == '\\' && i < text.size()) { out.push_back(text[i++]); continue; }
                if (d == q) break;
            }
            continue;
        }
        out.push_back(c);
        ++i;
    }
    return out;
}

// Reads a balanced block starting just after '{'; returns inner content and
// advances `i` past the matching '}'.
std::string read_block(std::string_view css, size_t& i) {
    size_t start = i;
    int depth = 1;
    while (i < css.size() && depth > 0) {
        char c = css[i];
        if (c == '{') { ++depth; ++i; }
        else if (c == '}') {
            --depth;
            if (depth == 0) break;
            ++i;
        } else if (c == '"' || c == '\'') {
            char q = c;
            ++i;
            while (i < css.size()) {
                char d = css[i++];
                if (d == '\\' && i < css.size()) { ++i; continue; }
                if (d == q) break;
            }
        } else if (c == '/' && i + 1 < css.size() && css[i + 1] == '*') {
            skip_comment(css, i);
        } else {
            ++i;
        }
    }
    size_t end = i;
    if (i < css.size() && css[i] == '}') ++i;
    return std::string(css.substr(start, end - start));
}

bool parse_media_query(std::string_view query, const AtRuleContext& ctx);

bool eval_media_feature(std::string_view feat, const AtRuleContext& ctx) {
    std::string f = ascii_lower(trim(feat));
    if (f.empty()) return true;
    // Handle parentheses around a feature.
    if (f.front() == '(' && f.back() == ')') f = trim(std::string_view(f).substr(1, f.size() - 2));
    size_t colon = f.find(':');
    if (colon != std::string::npos) {
        std::string name = trim(std::string_view(f).substr(0, colon));
        std::string val = trim(std::string_view(f).substr(colon + 1));
        auto value_px = [&](std::string_view v, float* out) -> bool {
            v = trim(v);
            std::string s(v);
            if (s.size() > 2 && s.compare(s.size() - 2, 2, "px") == 0) s = s.substr(0, s.size() - 2);
            float n = 0;
            if (!parse_float_strict(s, &n)) return false;
            *out = n;
            return true;
        };
        if (name == "min-width") {
            float v = 0;
            return value_px(val, &v) && ctx.viewport_width >= v;
        }
        if (name == "max-width") {
            float v = 0;
            return value_px(val, &v) && ctx.viewport_width <= v;
        }
        if (name == "min-height") {
            float v = 0;
            return value_px(val, &v) && ctx.viewport_height >= v;
        }
        if (name == "max-height") {
            float v = 0;
            return value_px(val, &v) && ctx.viewport_height <= v;
        }
        if (name == "width") {
            float v = 0;
            return value_px(val, &v) && std::abs(ctx.viewport_width - v) < 0.5f;
        }
        if (name == "height") {
            float v = 0;
            return value_px(val, &v) && std::abs(ctx.viewport_height - v) < 0.5f;
        }
        if (name == "orientation") return val == (ctx.viewport_width >= ctx.viewport_height ? "landscape" : "portrait");
        if (name == "prefers-color-scheme") return val == "light";
        if (name == "prefers-reduced-motion") return val == "no-preference";
        if (name == "color") return true;
        if (name == "min-resolution" || name == "max-resolution") return true;
        return false;
    }
    // Boolean feature / range syntax: width >= 600px etc.
    static const char* ops[] = {">=", "<=", ">", "<", "="};
    for (const char* op : ops) {
        size_t pos = f.find(op);
        if (pos != std::string::npos) {
            std::string left = trim(std::string_view(f).substr(0, pos));
            std::string right = trim(std::string_view(f).substr(pos + strlen(op)));
            float base = 0;
            if (left == "width") base = ctx.viewport_width;
            else if (left == "height") base = ctx.viewport_height;
            else return true;
            std::string rs = right;
            if (rs.size() > 2 && rs.compare(rs.size() - 2, 2, "px") == 0) rs = rs.substr(0, rs.size() - 2);
            float v = 0;
            if (!parse_float_strict(rs, &v)) return false;
            std::string o(op);
            if (o == ">=") return base >= v;
            if (o == "<=") return base <= v;
            if (o == ">") return base > v;
            if (o == "<") return base < v;
            return std::abs(base - v) < 0.5f;
        }
    }
    if (f == "color" || f == "color-index" || f == "grid" || f == "monochrome") return f == "color" || f == "grid";
    if (f == "hover" || f == "pointer" || f == "any-hover" || f == "any-pointer") return true;
    if (f == "prefers-color-scheme") return true;
    return false;
}

// Splits a media query list on top-level commas.
std::vector<std::string> split_top_level(std::string_view s, char sep) {
    std::vector<std::string> out;
    int depth = 0;
    size_t start = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '(') ++depth;
        else if (c == ')') { if (depth > 0) --depth; }
        else if (c == sep && depth == 0) {
            out.emplace_back(trim(s.substr(start, i - start)));
            start = i + 1;
        }
    }
    out.emplace_back(trim(s.substr(start)));
    return out;
}

bool parse_media_query_terms(std::string_view q, const AtRuleContext& ctx) {
    // Tokenize into words/parenthesized features.
    std::vector<std::string> tokens;
    size_t i = 0;
    while (i < q.size()) {
        while (i < q.size() && is_html_space(q[i])) ++i;
        if (i >= q.size()) break;
        if (q[i] == '(') {
            int depth = 1;
            size_t start = i;
            ++i;
            while (i < q.size() && depth > 0) {
                if (q[i] == '(') ++depth;
                else if (q[i] == ')') --depth;
                ++i;
            }
            tokens.emplace_back(q.substr(start, i - start));
        } else {
            size_t start = i;
            while (i < q.size() && !is_html_space(q[i]) && q[i] != '(') ++i;
            tokens.emplace_back(ascii_lower(q.substr(start, i - start)));
        }
    }
    if (tokens.empty()) return true;
    bool negate = false;
    bool has_type = false;
    bool type_ok = true;
    size_t idx = 0;
    if (tokens[idx] == "not") {
        // Distinguish "not screen and (...)" from "not (...)".
        if (idx + 1 < tokens.size() && tokens[idx + 1] != "(" && idx + 2 < tokens.size() && tokens[idx + 2] == "and") {
            negate = true;
            idx += 1;
        }
    }
    if (idx < tokens.size() && tokens[idx] != "and" && (tokens[idx].empty() || tokens[idx][0] != '(')) {
        has_type = true;
        const std::string& t = tokens[idx];
        if (t == "all" || t == "screen") type_ok = true;
        else if (t == "print" || t == "speech" || t == "tty" || t == "tv" || t == "projection" || t == "handheld" || t == "braille" || t == "embossed") type_ok = false;
        else type_ok = false;
        ++idx;
    }
    bool result = type_ok;
    bool saw_and = false;
    bool unknown = false;
    for (; idx < tokens.size(); ++idx) {
        const std::string& tok = tokens[idx];
        if (tok == "and") { saw_and = true; continue; }
        if (tok == "or") continue;
        if (tok == "not") { unknown = true; continue; }
        if (tok == "only") continue;
        if (!tok.empty() && tok[0] == '(') {
            result = result && eval_media_feature(tok, ctx);
            continue;
        }
        // Unexpected bare token after a media type (e.g. "screen" only).
        result = result && false;
    }
    (void)has_type; (void)saw_and; (void)unknown;
    if (negate) result = !result;
    return result;
}

bool parse_media_query(std::string_view query, const AtRuleContext& ctx) {
    std::string q = trim(query);
    if (q.empty()) return true;
    for (const std::string& part : split_top_level(q, ',')) {
        if (part.empty()) continue;
        if (parse_media_query_terms(part, ctx)) return true;
    }
    return false;
}

void parse_rules_into(std::string_view css, size_t& i, const AtRuleContext* at,
                      std::vector<CssRule>& out, size_t& order, bool top_level) {
    while (i < css.size()) {
        // Skip whitespace/comments.
        while (i < css.size()) {
            if (is_html_space(css[i])) { ++i; continue; }
            if (i + 1 < css.size() && css[i] == '/' && css[i + 1] == '*') { skip_comment(css, i); continue; }
            break;
        }
        if (i >= css.size()) break;
        if (css[i] == '}') { ++i; if (!top_level) return; continue; }
        if (css[i] == '@') {
            size_t start = i;
            ++i;
            while (i < css.size() && (isalnum((unsigned char)css[i]) || css[i] == '-')) ++i;
            std::string name = ascii_lower(css.substr(start + 1, i - start - 1));
            // Read prelude until '{' or ';' (respecting strings and parens).
            size_t prelude_start = i;
            int paren = 0;
            while (i < css.size()) {
                char c = css[i];
                if (c == '(') { ++paren; ++i; }
                else if (c == ')') { if (paren > 0) --paren; ++i; }
                else if (c == '{' || (c == ';' && paren == 0)) break;
                else if (c == '"' || c == '\'') {
                    char q = c; ++i;
                    while (i < css.size()) {
                        char d = css[i++];
                        if (d == '\\' && i < css.size()) { ++i; continue; }
                        if (d == q) break;
                    }
                } else if (c == '/' && i + 1 < css.size() && css[i + 1] == '*') {
                    skip_comment(css, i);
                } else {
                    ++i;
                }
            }
            std::string prelude = trim(std::string_view(css).substr(prelude_start, i - prelude_start));
            if (i >= css.size() || css[i] == ';') {
                if (i < css.size()) ++i;
                continue; // statement at-rule (@import, @charset, @namespace)
            }
            ++i; // skip '{'
            std::string inner = read_block(css, i);
            if (name == "media") {
                if (!at || parse_media_query(prelude, *at)) {
                    size_t j = 0;
                    parse_rules_into(inner, j, at, out, order, false);
                }
            } else if (name == "supports" || name == "layer" || name == "container" || name == "document" ||
                       name == "scope" || name == "-moz-document") {
                // Ignore nested blocks (keep behavior simple/predictable).
            } else if (name == "font-face" || name == "keyframes" || name == "-webkit-keyframes" || name == "page") {
                // Not supported in the first slice.
            }
            continue;
        }
        // Regular rule: prelude up to '{'.
        size_t sel_start = i;
        while (i < css.size() && css[i] != '{' && css[i] != '}') {
            if (css[i] == '/' && i + 1 < css.size() && css[i + 1] == '*') { skip_comment(css, i); continue; }
            if (css[i] == '"' || css[i] == '\'') {
                char q = css[i++];
                while (i < css.size()) {
                    char d = css[i++];
                    if (d == '\\' && i < css.size()) { ++i; continue; }
                    if (d == q) break;
                }
                continue;
            }
            ++i;
        }
        if (i >= css.size() || css[i] != '{') {
            if (i < css.size() && css[i] == '}') { ++i; if (!top_level) return; }
            else break;
            continue;
        }
        std::string sel_text = trim(std::string_view(css).substr(sel_start, i - sel_start));
        ++i; // '{'
        std::string body = read_block(css, i);
        if (sel_text.empty()) continue;
        SelectorList sels = parse_selector_list(sel_text);
        if (sels.selectors.empty()) continue;
        std::vector<Declaration> decls = parse_declarations(body);
        if (decls.empty()) continue;
        CssRule rule;
        rule.selectors = std::move(sels);
        rule.declarations = std::move(decls);
        rule.order = order++;
        out.push_back(std::move(rule));
    }
    (void)at;
}

} // namespace

std::vector<Declaration> parse_declarations(std::string_view text) {
    std::vector<Declaration> out;
    std::string clean = strip_comments(text);
    size_t i = 0;
    while (i < clean.size()) {
        // Find next ';' at top level.
        size_t start = i;
        int paren = 0;
        int brace = 0;
        char quote = 0;
        while (i < clean.size()) {
            char c = clean[i];
            if (quote) {
                if (c == '\\' && i + 1 < clean.size()) { i += 2; continue; }
                if (c == quote) quote = 0;
                ++i;
                continue;
            }
            if (c == '"' || c == '\'') { quote = c; ++i; continue; }
            if (c == '(') ++paren;
            else if (c == ')' && paren > 0) --paren;
            else if (c == '{') ++brace;
            else if (c == '}' && brace > 0) --brace;
            if (c == ';' && paren == 0 && brace == 0) break;
            ++i;
        }
        std::string_view chunk = std::string_view(clean).substr(start, i - start);
        if (i < clean.size() && clean[i] == ';') ++i;
        std::string s = trim(chunk);
        if (s.empty()) continue;
        // Find first ':' outside quotes/parens.
        size_t colon = std::string::npos;
        int p = 0;
        char q = 0;
        for (size_t k = 0; k < s.size(); ++k) {
            char c = s[k];
            if (q) {
                if (c == '\\' && k + 1 < s.size()) { ++k; continue; }
                if (c == q) q = 0;
                continue;
            }
            if (c == '"' || c == '\'') { q = c; continue; }
            if (c == '(') ++p;
            else if (c == ')' && p > 0) --p;
            else if (c == ':' && p == 0) { colon = k; break; }
        }
        if (colon == std::string::npos) continue;
        std::string name = ascii_lower(trim(std::string_view(s).substr(0, colon)));
        if (name.empty()) continue;
        std::string value = trim(std::string_view(s).substr(colon + 1));
        if (value.empty()) continue;
        bool important = false;
        // Detect trailing !important (case-insensitive, with optional whitespace).
        std::string low = ascii_lower(value);
        size_t imp = low.rfind("!important");
        if (imp != std::string::npos) {
            bool trailing = true;
            for (size_t k = imp + 10; k < low.size(); ++k) {
                if (!is_html_space(low[k])) { trailing = false; break; }
            }
            if (trailing) {
                important = true;
                value = trim(std::string_view(value).substr(0, imp));
            }
        }
        if (value.empty()) continue;
        Declaration d;
        d.name = std::move(name);
        d.value = std::move(value);
        d.important = important;
        out.push_back(std::move(d));
    }
    return out;
}

std::vector<CssRule> parse_stylesheet(std::string_view css, size_t order_start, const AtRuleContext* at) {
    std::vector<CssRule> rules;
    size_t i = 0;
    size_t order = order_start;
    parse_rules_into(css, i, at, rules, order, true);
    // Re-number when caller passed an explicit starting offset (keeps ordering stable
    // across multiple sheets).
    if (order_start != 0) {
        for (CssRule& r : rules) r.order += order_start;
    }
    return rules;
}

} // namespace swv
