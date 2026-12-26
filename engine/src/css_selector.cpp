#include "css.h"
#include "util.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace swv {

namespace {

struct SelParser {
    std::string_view s;
    size_t i = 0;

    void skip_ws() {
        while (i < s.size() && is_html_space(s[i])) ++i;
    }
    bool eof() const { return i >= s.size(); }
    char peek() const { return i < s.size() ? s[i] : '\0'; }
    bool consume(char c) {
        if (i < s.size() && s[i] == c) { ++i; return true; }
        return false;
    }

    std::string ident() {
        std::string out;
        while (i < s.size()) {
            unsigned char c = (unsigned char)s[i];
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                c == '-' || c == '_' || c >= 0x80) {
                out.push_back((char)c);
                ++i;
            } else if (c == '\\' && i + 1 < s.size()) {
                ++i;
                out.push_back(s[i++]);
            } else {
                break;
            }
        }
        return out;
    }

    std::string read_balanced() {
        // Assumes '(' was just consumed. Returns content up to matching ')'.
        std::string out;
        int depth = 1;
        while (i < s.size()) {
            char c = s[i++];
            if (c == '(') ++depth;
            else if (c == ')') {
                --depth;
                if (depth == 0) break;
            } else if (c == '"' || c == '\'') {
                out.push_back(c);
                while (i < s.size()) {
                    char d = s[i++];
                    out.push_back(d);
                    if (d == '\\' && i < s.size()) { out.push_back(s[i++]); continue; }
                    if (d == c) break;
                }
                continue;
            }
            out.push_back(c);
        }
        return out;
    }

    std::string read_string() {
        char q = s[i++];
        std::string out;
        while (i < s.size()) {
            char c = s[i++];
            if (c == '\\' && i < s.size()) { out.push_back(s[i++]); continue; }
            if (c == q) break;
            out.push_back(c);
        }
        return out;
    }

    void add_specificity(ComplexSelector& sel, int ids, int classes, int types) {
        sel.spec_ids += ids;
        sel.spec_classes += classes;
        sel.spec_types += types;
    }
    void add_selector_list_specificity(ComplexSelector& sel, const SelectorList& sub, bool is_where) {
        if (is_where) return;
        int best_i = 0, best_c = 0, best_t = 0;
        for (const auto& cs : sub.selectors) {
            if (cs.spec_ids > best_i || (cs.spec_ids == best_i && (cs.spec_classes > best_c ||
                (cs.spec_classes == best_c && cs.spec_types > best_t)))) {
                best_i = cs.spec_ids; best_c = cs.spec_classes; best_t = cs.spec_types;
            }
        }
        add_specificity(sel, best_i, best_c, best_t);
    }

    bool parse_attribute(SimpleSelector& ss, ComplexSelector& sel) {
        skip_ws();
        std::string name = ident();
        if (name.empty()) return false;
        ss.name = ascii_lower(name);
        skip_ws();
        if (consume(']')) { ss.op = AttrOp::Exists; return true; }
        char c = peek();
        AttrOp op = AttrOp::Exists;
        if (c == '=') { ++i; op = AttrOp::Equals; }
        else if (c == '~' && i + 1 < s.size() && s[i + 1] == '=') { i += 2; op = AttrOp::Includes; }
        else if (c == '|' && i + 1 < s.size() && s[i + 1] == '=') { i += 2; op = AttrOp::DashMatch; }
        else if (c == '^' && i + 1 < s.size() && s[i + 1] == '=') { i += 2; op = AttrOp::Prefix; }
        else if (c == '$' && i + 1 < s.size() && s[i + 1] == '=') { i += 2; op = AttrOp::Suffix; }
        else if (c == '*' && i + 1 < s.size() && s[i + 1] == '=') { i += 2; op = AttrOp::Substring; }
        else return false;
        skip_ws();
        if (peek() == '"' || peek() == '\'') ss.value = read_string();
        else {
            size_t start = i;
            while (i < s.size() && !is_html_space(s[i]) && s[i] != ']') ++i;
            ss.value = std::string(s.substr(start, i - start));
        }
        skip_ws();
        if (i < s.size() && (s[i] == 'i' || s[i] == 'I')) {
            ss.ci = true;
            ++i;
            skip_ws();
        }
        if (!consume(']')) return false;
        ss.op = op;
        return true;
    }

    bool parse_compound(CompoundSelector& comp, ComplexSelector& sel, bool& ok) {
        ok = true;
        bool any = false;
        // Optional type/universal at the start.
        if (peek() == '*') {
            ++i;
            SimpleSelector ss;
            ss.kind = SimpleSelector::Kind::Universal;
            comp.parts.push_back(ss);
            any = true;
        } else if (peek() != '#' && peek() != '.' && peek() != '[' && peek() != ':' && peek() != '\0') {
            std::string name = ident();
            if (!name.empty()) {
                SimpleSelector ss;
                ss.kind = SimpleSelector::Kind::Type;
                ss.name = ascii_lower(name);
                comp.parts.push_back(ss);
                add_specificity(sel, 0, 0, 1);
                any = true;
            }
        }
        for (;;) {
            char c = peek();
            if (c == '#') {
                ++i;
                std::string name = ident();
                if (name.empty()) { ok = false; return false; }
                SimpleSelector ss;
                ss.kind = SimpleSelector::Kind::Id;
                ss.name = name;
                comp.parts.push_back(ss);
                add_specificity(sel, 1, 0, 0);
                any = true;
            } else if (c == '.') {
                ++i;
                std::string name = ident();
                if (name.empty()) { ok = false; return false; }
                SimpleSelector ss;
                ss.kind = SimpleSelector::Kind::Class;
                ss.name = name;
                comp.parts.push_back(ss);
                add_specificity(sel, 0, 1, 0);
                any = true;
            } else if (c == '[') {
                ++i;
                SimpleSelector ss;
                ss.kind = SimpleSelector::Kind::Attribute;
                if (!parse_attribute(ss, sel)) { ok = false; return false; }
                comp.parts.push_back(ss);
                add_specificity(sel, 0, 1, 0);
                any = true;
            } else if (c == ':') {
                ++i;
                bool element = false;
                if (consume(':')) element = true;
                std::string name = ascii_lower(ident());
                if (name.empty()) { ok = false; return false; }
                SimpleSelector ss;
                std::string arg;
                if (peek() == '(') {
                    ++i;
                    arg = read_balanced();
                }
                if (element) {
                    ss.kind = SimpleSelector::Kind::PseudoElement;
                    ss.name = name;
                    ss.arg = arg;
                    comp.parts.push_back(ss);
                    add_specificity(sel, 0, 0, 1);
                } else {
                    ss.kind = SimpleSelector::Kind::PseudoClass;
                    ss.name = name;
                    ss.arg = arg;
                    if (name == "not" || name == "is" || name == "where") {
                        ss.sub = std::make_shared<SelectorList>(parse_selector_list(arg));
                        add_selector_list_specificity(sel, *ss.sub, name == "where");
                    } else {
                        add_specificity(sel, 0, 1, 0);
                    }
                    comp.parts.push_back(ss);
                }
                any = true;
            } else {
                break;
            }
        }
        return any;
    }

    bool parse_complex(ComplexSelector& sel) {
        skip_ws();
        for (;;) {
            CompoundSelector comp;
            bool ok = true;
            if (!parse_compound(comp, sel, ok)) return false;
            if (!ok) return false;
            sel.compounds.push_back(std::move(comp));

            // Combinator
            size_t before_ws = i;
            skip_ws();
            bool had_ws = i > before_ws;
            char c = peek();
            Combinator comb = Combinator::None;
            if (c == '>' || c == '+' || c == '~') {
                ++i;
                comb = c == '>' ? Combinator::Child : (c == '+' ? Combinator::Adjacent : Combinator::GeneralSibling);
                skip_ws();
            } else if (c == ',' || c == '\0') {
                break;
            } else if (had_ws) {
                comb = Combinator::Descendant;
            } else {
                // Unexpected trailing characters: reject this complex selector.
                return false;
            }
            sel.combinators.push_back(comb);
        }
        return true;
    }

    SelectorList parse_list() {
        SelectorList list;
        size_t guard = 0;
        while (!eof() && guard++ < 4096) {
            skip_ws();
            if (eof()) break;
            if (peek() == ',') { ++i; continue; }
            ComplexSelector sel;
            size_t start = i;
            if (!parse_complex(sel)) {
                // Skip to next comma at top level.
                int depth = 0;
                while (i < s.size()) {
                    char c = s[i++];
                    if (c == '(' || c == '[') ++depth;
                    else if (c == ')' || c == ']') { if (depth > 0) --depth; }
                    else if (c == ',' && depth == 0) break;
                }
                if (i == start) ++i;
                continue;
            }
            skip_ws();
            if (!sel.compounds.empty()) list.selectors.push_back(std::move(sel));
            if (peek() == ',') ++i;
            else if (!eof()) {
                // Skip any trailing garbage to the next comma.
                int depth = 0;
                while (i < s.size()) {
                    char c = s[i++];
                    if (c == '(' || c == '[') ++depth;
                    else if (c == ')' || c == ']') { if (depth > 0) --depth; }
                    else if (c == ',' && depth == 0) break;
                }
            }
        }
        return list;
    }
};

} // namespace

SelectorList parse_selector_list(std::string_view text) {
    SelParser p{text, 0};
    return p.parse_list();
}

bool selector_list_valid(const SelectorList& list) {
    return !list.selectors.empty();
}

static bool class_list_contains(const Node* node, std::string_view cls) {
    const std::string* v = node->attr("class");
    if (!v) return false;
    std::string_view s = *v;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && is_html_space(s[i])) ++i;
        size_t start = i;
        while (i < s.size() && !is_html_space(s[i])) ++i;
        if (i > start && s.substr(start, i - start) == cls) return true;
    }
    return false;
}

static bool attr_match(const Node* node, const SimpleSelector& ss) {
    const std::string* v = node->attr(ss.name);
    if (!v) return false;
    if (ss.op == AttrOp::Exists) return true;
    std::string val = ss.ci ? ascii_lower(*v) : *v;
    std::string want = ss.ci ? ascii_lower(ss.value) : ss.value;
    switch (ss.op) {
        case AttrOp::Exists: return true;
        case AttrOp::Equals: return val == want;
        case AttrOp::Includes: {
            if (want.empty()) return false;
            std::string padded = " " + val + " ";
            return padded.find(" " + want + " ") != std::string::npos;
        }
        case AttrOp::DashMatch: return val == want || (val.size() > want.size() && val.compare(0, want.size(), want) == 0 && val[want.size()] == '-');
        case AttrOp::Prefix: return !want.empty() && val.compare(0, want.size(), want) == 0;
        case AttrOp::Suffix: return !want.empty() && val.size() >= want.size() && val.compare(val.size() - want.size(), want.size(), want) == 0;
        case AttrOp::Substring: return !want.empty() && val.find(want) != std::string::npos;
    }
    return false;
}

struct NthExpr { int a = 0, b = 0; bool valid = false; };

static NthExpr parse_nth(std::string_view arg) {
    NthExpr e;
    std::string s = ascii_lower(trim(arg));
    // Remove whitespace.
    std::string t;
    for (char c : s) if (!is_html_space(c)) t.push_back(c);
    if (t == "odd") { e.a = 2; e.b = 1; e.valid = true; return e; }
    if (t == "even") { e.a = 2; e.b = 0; e.valid = true; return e; }
    if (t.empty()) return e;
    size_t npos = t.find('n');
    if (npos == std::string::npos) {
        float v = 0;
        if (!parse_float_strict(t, &v)) return e;
        e.a = 0; e.b = (int)v; e.valid = true;
        return e;
    }
    std::string a_part = t.substr(0, npos);
    std::string b_part = t.substr(npos + 1);
    int a = 1;
    if (a_part.empty() || a_part == "+") a = 1;
    else if (a_part == "-") a = -1;
    else {
        float v = 0;
        if (!parse_float_strict(a_part, &v)) return e;
        a = (int)v;
    }
    int b = 0;
    if (!b_part.empty()) {
        float v = 0;
        if (!parse_float_strict(b_part, &v)) return e;
        b = (int)v;
    }
    e.a = a; e.b = b; e.valid = true;
    return e;
}

static bool nth_matches(int index, const NthExpr& e) {
    if (!e.valid) return false;
    if (e.a == 0) return index == e.b;
    int diff = index - e.b;
    if (e.a > 0) return diff >= 0 && diff % e.a == 0;
    return diff <= 0 && (-diff) % (-e.a) == 0;
}

static bool element_is(const Node* node, std::string_view tag) {
    return node && node->is_element() && node->tag == tag;
}

static int element_index_from_start(const Node* node) {
    if (!node->parent) return 1;
    int idx = 0;
    for (const Node* c : node->parent->children) {
        if (c->is_element()) {
            ++idx;
            if (c == node) return idx;
        }
    }
    return idx;
}

static int element_index_from_end(const Node* node) {
    if (!node->parent) return 1;
    int idx = 0;
    for (size_t i = node->parent->children.size(); i > 0; --i) {
        const Node* c = node->parent->children[i - 1];
        if (c->is_element()) {
            ++idx;
            if (c == node) return idx;
        }
    }
    return idx;
}

static int type_index(const Node* node, bool from_end) {
    if (!node->parent) return 1;
    int idx = 0;
    if (!from_end) {
        for (const Node* c : node->parent->children) {
            if (c->is_element() && c->tag == node->tag) {
                ++idx;
                if (c == node) return idx;
            }
        }
    } else {
        for (size_t i = node->parent->children.size(); i > 0; --i) {
            const Node* c = node->parent->children[i - 1];
            if (c->is_element() && c->tag == node->tag) {
                ++idx;
                if (c == node) return idx;
            }
        }
    }
    return idx;
}

static bool simple_matches(const Node* node, const SimpleSelector& ss) {
    switch (ss.kind) {
        case SimpleSelector::Kind::Universal: return true;
        case SimpleSelector::Kind::Type: return node->tag == ss.name;
        case SimpleSelector::Kind::Id: {
            const std::string* v = node->attr("id");
            return v && *v == ss.name;
        }
        case SimpleSelector::Kind::Class: return class_list_contains(node, ss.name);
        case SimpleSelector::Kind::Attribute: return attr_match(node, ss);
        case SimpleSelector::Kind::PseudoElement: return false;
        case SimpleSelector::Kind::PseudoClass: break;
    }
    const std::string& p = ss.name;
    if (p == "first-child") return element_index_from_start(node) == 1;
    if (p == "last-child") return element_index_from_end(node) == 1;
    if (p == "only-child") return element_index_from_start(node) == 1 && element_index_from_end(node) == 1;
    if (p == "first-of-type") return type_index(node, false) == 1;
    if (p == "last-of-type") return type_index(node, true) == 1;
    if (p == "only-of-type") return type_index(node, false) == 1 && type_index(node, true) == 1;
    if (p == "nth-child") return nth_matches(element_index_from_start(node), parse_nth(ss.arg));
    if (p == "nth-last-child") return nth_matches(element_index_from_end(node), parse_nth(ss.arg));
    if (p == "nth-of-type") return nth_matches(type_index(node, false), parse_nth(ss.arg));
    if (p == "nth-last-of-type") return nth_matches(type_index(node, true), parse_nth(ss.arg));
    if (p == "root") return node->parent && node->parent->type == NodeType::Document;
    if (p == "empty") {
        for (const Node* c : node->children) {
            if (c->is_element()) return false;
            if (c->is_text() && !c->data.empty()) return false;
        }
        return true;
    }
    if (p == "not") return ss.sub && !selector_list_matches(node, *ss.sub);
    if (p == "is" || p == "where") return ss.sub && selector_list_matches(node, *ss.sub);
    if (p == "checked") return node->has_attr("checked") || node->has_attr("selected");
    if (p == "disabled") return node->has_attr("disabled");
    if (p == "enabled") return node->is_element() && !node->has_attr("disabled");
    if (p == "link" || p == "any-link") {
        return (node->tag == "a" || node->tag == "area") && node->has_attr("href");
    }
    if (p == "required") return node->has_attr("required");
    if (p == "optional") return !node->has_attr("required");
    if (p == "read-only") return !node->has_attr("contenteditable");
    if (p == "read-write") return node->has_attr("contenteditable");
    // Dynamic/unknown pseudo-classes never match a static document.
    return false;
}

static bool compound_matches(const Node* node, const CompoundSelector& comp) {
    if (!node || !node->is_element()) return false;
    if (comp.parts.empty()) return false;
    for (const SimpleSelector& ss : comp.parts) {
        if (!simple_matches(node, ss)) return false;
    }
    return true;
}

static bool match_complex_at(const Node* node, const ComplexSelector& sel, size_t idx) {
    if (!compound_matches(node, sel.compounds[idx])) return false;
    if (idx == 0) return true;
    Combinator comb = sel.combinators[idx - 1];
    switch (comb) {
        case Combinator::Descendant: {
            for (const Node* a = node->parent; a; a = a->parent) {
                if (a->is_element() && match_complex_at(a, sel, idx - 1)) return true;
            }
            return false;
        }
        case Combinator::Child: {
            const Node* p = node->parent;
            return p && p->is_element() && match_complex_at(p, sel, idx - 1);
        }
        case Combinator::Adjacent: {
            const Node* prev = node->prev_element_sibling();
            return prev && match_complex_at(prev, sel, idx - 1);
        }
        case Combinator::GeneralSibling: {
            for (const Node* prev = node->prev_element_sibling(); prev; prev = prev->prev_element_sibling()) {
                if (match_complex_at(prev, sel, idx - 1)) return true;
            }
            return false;
        }
        case Combinator::None: return false;
    }
    return false;
}

bool complex_selector_matches(const Node* node, const ComplexSelector& selector) {
    if (!node || !node->is_element() || selector.compounds.empty()) return false;
    if (selector.compounds.size() == 1) return compound_matches(node, selector.compounds[0]);
    return match_complex_at(node, selector, selector.compounds.size() - 1);
}

bool selector_list_matches(const Node* node, const SelectorList& list) {
    for (const ComplexSelector& sel : list.selectors) {
        if (complex_selector_matches(node, sel)) return true;
    }
    return false;
}

} // namespace swv
