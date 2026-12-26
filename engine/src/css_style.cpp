#include "css.h"
#include "css_internal.h"
#include "util.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

namespace swv {

namespace {

const char* kUaCss = R"CSS(
html, body, div, p, h1, h2, h3, h4, h5, h6, ul, ol, dl, dt, dd, pre, blockquote, header, footer,
nav, main, section, article, aside, figure, figcaption, form, fieldset, legend, hr, address, center,
details, summary, menu, dir, table, thead, tbody, tfoot, tr, td, th, caption { display: block; }
head, style, script, title, meta, link, base, template, param, source, track, datalist, noframes { display: none; }
li { display: list-item; }
body { margin: 8px; }
h1 { font-size: 2em; font-weight: bold; margin: 0.67em 0; }
h2 { font-size: 1.5em; font-weight: bold; margin: 0.83em 0; }
h3 { font-size: 1.17em; font-weight: bold; margin: 1em 0; }
h4 { font-size: 1em; font-weight: bold; margin: 1.33em 0; }
h5 { font-size: 0.83em; font-weight: bold; margin: 1.67em 0; }
h6 { font-size: 0.67em; font-weight: bold; margin: 2.33em 0; }
p { margin: 1em 0; }
ul, ol, menu, dir { margin: 1em 0; padding-left: 40px; }
dl { margin: 1em 0; }
dd { margin-left: 40px; }
blockquote, figure { margin: 1em 40px; }
pre { font-family: monospace; white-space: pre; margin: 1em 0; }
code, kbd, samp, tt { font-family: monospace; }
b, strong { font-weight: bold; }
i, em, cite, var, dfn { font-style: italic; }
u, ins { text-decoration: underline; }
s, strike, del { text-decoration: line-through; }
small { font-size: 0.833em; }
big { font-size: 1.167em; }
a[href] { color: #0000ee; text-decoration: underline; }
img { display: inline-block; }
svg, canvas, video { display: inline-block; }
input, button, select, textarea { display: inline-block; font-size: 13.333px; font-family: sans-serif; }
button { background-color: #e9e9ed; border: 1px solid #767676; padding: 1px 6px; }
input { background-color: #ffffff; border: 1px solid #767676; padding: 1px 2px; }
textarea { background-color: #ffffff; border: 1px solid #767676; padding: 2px; white-space: pre-wrap; }
select { background-color: #ffffff; border: 1px solid #767676; }
hr { border: 1px solid #999999; margin: 8px 0; }
table { border-collapse: separate; }
th { font-weight: bold; }
center { text-align: center; }
fieldset { border: 1px solid #c0c0c0; padding: 0.35em 0.75em 0.625em; margin: 0 2px; }
[hidden] { display: none; }
)CSS";

struct Candidate {
    bool important = false;
    int origin = 0; // 0 UA, 1 author, 2 inline
    int spec_ids = 0, spec_classes = 0, spec_types = 0;
    size_t order = 0;
    size_t decl_index = 0;
    const Declaration* decl = nullptr;
};

bool candidate_less(const Candidate& a, const Candidate& b) {
    if (a.important != b.important) return a.important < b.important;
    if (a.origin != b.origin) return a.origin < b.origin;
    if (a.spec_ids != b.spec_ids) return a.spec_ids < b.spec_ids;
    if (a.spec_classes != b.spec_classes) return a.spec_classes < b.spec_classes;
    if (a.spec_types != b.spec_types) return a.spec_types < b.spec_types;
    if (a.order != b.order) return a.order < b.order;
    return a.decl_index < b.decl_index;
}

ComputedStyle make_initial() {
    ComputedStyle s;
    s.display = Display::Inline;
    s.color = Color{0, 0, 0, 255};
    s.background = Color{0, 0, 0, 0};
    s.font_size = 16.f;
    s.font_weight = 400;
    s.italic = false;
    s.font_family = "sans-serif";
    s.line_height = 19.2f;
    s.text_align = TextAlign::Left;
    s.white_space = WhiteSpace::Normal;
    s.underline = false;
    s.line_through = false;
    s.box_sizing = BoxSizing::ContentBox;
    s.width = Length::Auto();
    s.height = Length::Auto();
    s.min_width = Length::Auto();
    s.max_width = Length::Auto();
    s.min_height = Length::Auto();
    s.max_height = Length::Auto();
    for (int i = 0; i < 4; ++i) {
        s.margin[i] = Length::Px(0);
        s.padding[i] = Length::Px(0);
        s.border[i].width = 0;
        s.border[i].solid = false;
        s.border[i].color = Color{0, 0, 0, 255};
    }
    s.border_radius = 0;
    return s;
}

ComputedStyle inherit_from_parent(const ComputedStyle& parent) {
    ComputedStyle s = make_initial();
    s.display = Display::Inline;
    s.color = parent.color;
    s.font_size = parent.font_size;
    s.font_weight = parent.font_weight;
    s.italic = parent.italic;
    s.font_family = parent.font_family;
    s.line_height = parent.line_height;
    s.text_align = parent.text_align;
    s.white_space = parent.white_space;
    s.underline = parent.underline;
    s.line_through = parent.line_through;
    s.custom_props = parent.custom_props;
    return s;
}

} // namespace

const ComputedStyle& StyleEngine::initial_style() {
    static const ComputedStyle s = make_initial();
    return s;
}

const std::vector<CssRule>& StyleEngine::ua_rules() {
    static const std::vector<CssRule> rules = parse_stylesheet(kUaCss, 0, nullptr);
    return rules;
}

namespace {

ComputedStyle compute_element_style(const Node* element, const ComputedStyle& parent,
                                    const std::vector<CssRule>& ua, const std::vector<CssRule>& author,
                                    float vw, float vh, float root_fs) {
    ComputedStyle s = inherit_from_parent(parent);

    std::vector<Candidate> cands;
    auto collect = [&](const std::vector<CssRule>& list, int origin) {
        for (const CssRule& rule : list) {
            for (const ComplexSelector& sel : rule.selectors.selectors) {
                if (!complex_selector_matches(element, sel)) continue;
                for (size_t d = 0; d < rule.declarations.size(); ++d) {
                    Candidate c;
                    c.important = rule.declarations[d].important;
                    c.origin = origin;
                    c.spec_ids = sel.spec_ids;
                    c.spec_classes = sel.spec_classes;
                    c.spec_types = sel.spec_types;
                    c.order = rule.order;
                    c.decl_index = d;
                    c.decl = &rule.declarations[d];
                    cands.push_back(c);
                }
                break; // Highest-specificity matching selector of a rule applies; all share declarations.
            }
        }
    };
    collect(ua, 0);
    collect(author, 1);

    // Inline style attribute.
    std::vector<Declaration> inline_decls;
    const std::string* style_attr = element->attr("style");
    if (style_attr && !style_attr->empty()) {
        inline_decls = parse_declarations(*style_attr);
        for (size_t d = 0; d < inline_decls.size(); ++d) {
            Candidate c;
            c.important = inline_decls[d].important;
            c.origin = 2;
            c.spec_ids = 1; c.spec_classes = 0; c.spec_types = 0;
            c.order = (size_t)-1;
            c.decl_index = d;
            c.decl = &inline_decls[d];
            cands.push_back(c);
        }
    }
    std::stable_sort(cands.begin(), cands.end(), candidate_less);

    // Pass 1: font-size (so em-based lengths resolve correctly).
    bool lh_pending = false;
    float lh_value = 0.f;
    bool lh_unitless = false;
    for (const Candidate& c : cands) {
        if (c.decl->name != "font-size") continue;
        apply_property(s, c.decl->name, c.decl->value, parent, vw, vh, root_fs, &lh_pending, &lh_value, &lh_unitless);
    }
    // Pass 2: everything else.
    for (const Candidate& c : cands) {
        if (c.decl->name == "font-size") continue;
        apply_property(s, c.decl->name, c.decl->value, parent, vw, vh, root_fs, &lh_pending, &lh_value, &lh_unitless);
    }
    // Snap display: some tags styled as list-item handled in apply_property.
    finalize_style(s, lh_pending, lh_value, lh_unitless);
    return s;
}

} // namespace

void StyleEngine::compute(Document& doc, const std::vector<std::string>& author_sheets,
                          float viewport_width, float viewport_height) {
    styles_.clear();
    root_font_size_ = 16.f;

    AtRuleContext at;
    at.viewport_width = viewport_width;
    at.viewport_height = viewport_height;

    std::vector<CssRule> author;
    {
        size_t order = 0;
        for (const std::string& sheet : author_sheets) {
            std::vector<CssRule> parsed = parse_stylesheet(sheet, 0, &at);
            for (CssRule& r : parsed) {
                r.order = order++;
                author.push_back(std::move(r));
            }
        }
    }
    const std::vector<CssRule>& ua = ua_rules();

    Node* html = doc.document_element();
    if (!html) return;
    ComputedStyle root_parent = make_initial();
    // Root element gets the initial parent style; inherited defaults such as 16px are in `root_parent`.
    ComputedStyle root_style = compute_element_style(html, root_parent, ua, author, viewport_width, viewport_height, 16.f);
    root_font_size_ = root_style.font_size > 0 ? root_style.font_size : 16.f;
    styles_[html] = std::move(root_style);

    // Iterative/recursive walk over element descendants.
    std::function<void(const Node*, const ComputedStyle&)> walk = [&](const Node* parent_node, const ComputedStyle& parent_style) {
        for (const Node* child : parent_node->children) {
            if (!child->is_element()) continue;
            ComputedStyle cs = compute_element_style(child, parent_style, ua, author, viewport_width, viewport_height, root_font_size_);
            styles_[child] = std::move(cs);
            const ComputedStyle& stored = styles_[child];
            walk(child, stored);
        }
    };
    walk(html, styles_[html]);
}

const ComputedStyle* StyleEngine::get(const Node* node) const {
    auto it = styles_.find(node);
    if (it == styles_.end()) return nullptr;
    return &it->second;
}

const ComputedStyle& StyleEngine::style_for(const Node* node) const {
    auto it = styles_.find(node);
    if (it == styles_.end()) return initial_style();
    return it->second;
}

} // namespace swv
