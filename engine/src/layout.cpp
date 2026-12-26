#include "layout.h"

#include "gdi_text.h"
#include "util.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace swv {

namespace {

struct Atomic {
    float ml = 0, mt = 0, mr = 0, mb = 0;
    float border_w = 0, border_h = 0;
    float outer_w = 0, outer_h = 0;
    std::vector<DrawCmd> cmds; // relative to border-box top-left
    std::vector<HitBox> hits;  // relative to border-box top-left
};

struct LayoutContext {
    const StyleEngine& styles;
    GdiText* text = nullptr;
    float vw = 0, vh = 0;
    std::vector<DrawCmd> cmds;
    std::vector<Atomic> atomics;
    std::vector<HitBox> hits;
};

struct BlockResult {
    float margin_left = 0, margin_right = 0, margin_top = 0, margin_bottom = 0;
    float border_x = 0, border_y = 0, border_w = 0, border_h = 0;
    float content_x = 0, content_y = 0, content_w = 0, content_h = 0;
    float outer_height = 0;
};

struct InlineItem {
    enum class Kind { Text, Atomic, Break } kind = Kind::Text;
    std::string text;
    const ComputedStyle* style = nullptr;
    Node* node = nullptr;
    size_t atomic_idx = 0;
};

static float resolve_px(const Length& l, float base) {
    switch (l.kind) {
        case LengthKind::Px: return l.px;
        case LengthKind::Percent: return l.pct / 100.f * base;
        case LengthKind::Auto: return 0.f;
    }
    return 0.f;
}

static bool is_replaced_tag(const std::string& tag) {
    return tag == "img" || tag == "input" || tag == "button" || tag == "select" || tag == "textarea" ||
           tag == "canvas" || tag == "video" || tag == "audio" || tag == "iframe" || tag == "svg" ||
           tag == "object" || tag == "embed" || tag == "progress" || tag == "meter";
}

static float attr_dim(const Node* n, const char* name, float fallback) {
    const std::string* v = n->attr(name);
    if (!v) return fallback;
    std::string s = trim(*v);
    if (s.empty()) return fallback;
    // Strip an optional CSS unit suffix (e.g. "100px").
    size_t num_end = 0;
    while (num_end < s.size() && ((s[num_end] >= '0' && s[num_end] <= '9') || s[num_end] == '.' ||
                                  (num_end == 0 && (s[num_end] == '+' || s[num_end] == '-')))) {
        ++num_end;
    }
    if (num_end == 0) return fallback;
    float f = 0;
    if (!parse_float_strict(std::string_view(s).substr(0, num_end), &f)) return fallback;
    return f;
}

struct ReplacedInfo {
    bool is_replaced = false;
    bool has_default_w = false, has_default_h = false;
    float w = 0, h = 0;
};

static ReplacedInfo replaced_info(const Node* n, const ComputedStyle& style) {
    ReplacedInfo ri;
    if (!n || !n->is_element() || !is_replaced_tag(n->tag)) return ri;
    ri.is_replaced = true;
    const std::string& tag = n->tag;
    float dw = 0, dh = 0;
    bool has_dw = false, has_dh = false;
    if (tag == "img") { dw = 64; dh = 64; has_dw = has_dh = true; }
    else if (tag == "input") { dw = 160; dh = 22; has_dw = has_dh = true; }
    else if (tag == "select") { dw = 140; dh = 24; has_dw = has_dh = true; }
    else if (tag == "textarea") { dw = 180; dh = 48; has_dw = has_dh = true; }
    else if (tag == "audio") { dw = 300; dh = 40; has_dw = has_dh = true; }
    else if (tag == "progress" || tag == "meter") { dw = 160; dh = 16; has_dw = has_dh = true; }
    else if (tag == "canvas" || tag == "video" || tag == "iframe" || tag == "svg" || tag == "object" ||
             tag == "embed") {
        dw = 300; dh = 150; has_dw = has_dh = true;
    }
    // button: sized by its content; no default dimensions.
    float aw = attr_dim(n, "width", -1.f);
    float ah = attr_dim(n, "height", -1.f);
    if (aw >= 0) { dw = aw; has_dw = true; }
    if (ah >= 0) { dh = ah; has_dh = true; }
    if (!style.width.is_auto()) has_dw = false;
    if (!style.height.is_auto()) has_dh = false;
    ri.w = dw; ri.h = dh; ri.has_default_w = has_dw; ri.has_default_h = has_dh;
    return ri;
}

static std::u32string utf8_to_u32(std::string_view s) {
    std::u32string out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) out.push_back(decode_utf8(s, i));
    return out;
}

static std::string u32_to_utf8(const std::u32string& s) {
    std::string out;
    out.reserve(s.size() * 2);
    for (uint32_t cp : s) append_utf8(out, cp);
    return out;
}

static float measure_str(LayoutContext& ctx, const std::string& text, const ComputedStyle& style) {
    return ctx.text->measure(text, style.font_family, style.font_size, style.font_weight, style.italic);
}

static float measure_collapsed_text(LayoutContext& ctx, std::string_view data, const ComputedStyle& style) {
    if (data.empty()) return 0.f;
    if (style.white_space == WhiteSpace::Pre || style.white_space == WhiteSpace::PreWrap) {
        // Max line width, splitting on newlines.
        float maxw = 0;
        std::string line;
        auto measure_line = [&]() {
            float w = measure_str(ctx, line, style);
            if (w > maxw) maxw = w;
            line.clear();
        };
        for (char c : data) {
            if (c == '\n') measure_line();
            else if (c != '\r') line.push_back(c);
        }
        measure_line();
        return maxw;
    }
    std::string collapsed;
    bool in_ws = true; // trims leading whitespace
    for (char c : data) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f') {
            in_ws = true;
        } else {
            if (in_ws && !collapsed.empty()) collapsed.push_back(' ');
            in_ws = false;
            collapsed.push_back(c);
        }
    }
    return measure_str(ctx, collapsed, style);
}

static float intrinsic_content_width(LayoutContext& ctx, const Node* node, const ComputedStyle& style, float avail);

static float intrinsic_border_width(LayoutContext& ctx, const Node* node, const ComputedStyle& style, float avail) {
    float content = intrinsic_content_width(ctx, node, style, avail);
    float pad = resolve_px(style.padding[1], avail) + resolve_px(style.padding[3], avail);
    float bor = 0;
    for (int i = 0; i < 4; ++i) if (style.border[i].solid && style.border[i].width > 0) bor += style.border[i].width;
    float mar = style.margin[1].is_auto() ? 0 : resolve_px(style.margin[1], avail);
    mar += style.margin[3].is_auto() ? 0 : resolve_px(style.margin[3], avail);
    return std::max(0.f, content) + std::max(0.f, pad) + bor + mar;
}

static float intrinsic_inline_flow(LayoutContext& ctx, const Node* parent, const ComputedStyle& parent_style, float avail) {
    float cur = 0, maxw = 0;
    for (const Node* c : parent->children) {
        if (c->is_text()) {
            cur += measure_collapsed_text(ctx, c->data, parent_style);
            if (cur > maxw) maxw = cur;
        } else if (c->is_element()) {
            const ComputedStyle* cs = ctx.styles.get(c);
            if (!cs || cs->display == Display::None) continue;
            if (cs->display == Display::Block || cs->display == Display::ListItem) {
                if (cur > maxw) maxw = cur;
                cur = 0;
                float w = intrinsic_border_width(ctx, c, *cs, avail);
                if (w > maxw) maxw = w;
            } else if (c->tag == "br") {
                if (cur > maxw) maxw = cur;
                cur = 0;
            } else if (cs->display == Display::InlineBlock) {
                cur += intrinsic_border_width(ctx, c, *cs, avail);
                if (cur > maxw) maxw = cur;
            } else {
                cur += intrinsic_inline_flow(ctx, c, *cs, avail);
                if (cur > maxw) maxw = cur;
            }
        }
    }
    return std::max(maxw, cur);
}

static float intrinsic_content_width(LayoutContext& ctx, const Node* node, const ComputedStyle& style, float avail) {
    if (!node || !node->is_element()) return 0.f;
    ReplacedInfo ri = replaced_info(node, style);
    if (ri.is_replaced && ri.has_default_w) return std::max(0.f, ri.w);
    if (node->tag == "input" || node->tag == "select" || node->tag == "textarea") return ri.has_default_w ? ri.w : 160.f;
    return intrinsic_inline_flow(ctx, node, style, avail);
}

static BlockResult layout_block(LayoutContext& ctx, Node* node, const ComputedStyle& style, float outer_x, float y,
                                float avail_w, bool shrink_to_fit);

static InlineItem make_atomic_item(LayoutContext& ctx, Node* child, const ComputedStyle& cs, float avail_w) {
    InlineItem it;
    it.kind = InlineItem::Kind::Atomic;
    it.style = &cs;
    it.node = child;
    size_t start = ctx.cmds.size();
    size_t hit_start = ctx.hits.size();
    BlockResult r = layout_block(ctx, child, cs, 0.f, 0.f, avail_w, true);
    Atomic a;
    a.ml = r.margin_left; a.mt = r.margin_top; a.mr = r.margin_right; a.mb = r.margin_bottom;
    a.border_w = r.border_w; a.border_h = r.border_h;
    a.outer_w = r.margin_left + r.border_w + r.margin_right;
    a.outer_h = r.margin_top + r.border_h + r.margin_bottom;
    a.cmds.assign(ctx.cmds.begin() + (ptrdiff_t)start, ctx.cmds.end());
    ctx.cmds.erase(ctx.cmds.begin() + (ptrdiff_t)start, ctx.cmds.end());
    for (DrawCmd& c : a.cmds) {
        c.x -= r.border_x;
        c.y -= r.border_y;
    }
    a.hits.assign(ctx.hits.begin() + (ptrdiff_t)hit_start, ctx.hits.end());
    ctx.hits.erase(ctx.hits.begin() + (ptrdiff_t)hit_start, ctx.hits.end());
    for (HitBox& hb : a.hits) {
        hb.x -= r.border_x;
        hb.y -= r.border_y;
    }
    ctx.atomics.push_back(std::move(a));
    it.atomic_idx = ctx.atomics.size() - 1;
    return it;
}

static void collect_inline(LayoutContext& ctx, Node* el, const ComputedStyle& style, std::vector<InlineItem>& items,
                           float avail_w) {
    for (Node* child : el->children) {
        if (child->is_text()) {
            InlineItem it;
            it.kind = InlineItem::Kind::Text;
            it.text = child->data;
            it.style = &style;
            it.node = child;
            items.push_back(std::move(it));
            continue;
        }
        if (!child->is_element()) continue;
        const ComputedStyle* cs = ctx.styles.get(child);
        if (!cs || cs->display == Display::None) continue;
        if (child->tag == "br") {
            InlineItem it;
            it.kind = InlineItem::Kind::Break;
            items.push_back(std::move(it));
            continue;
        }
        if (cs->display == Display::InlineBlock) {
            items.push_back(make_atomic_item(ctx, child, *cs, avail_w));
            continue;
        }
        collect_inline(ctx, child, *cs, items, avail_w);
    }
}

// ---------------------------------------------------------------------------
// Inline formatting (line building)
// ---------------------------------------------------------------------------

struct Run {
    bool atomic = false;
    float x = 0, w = 0;
    std::string text;
    const ComputedStyle* style = nullptr;
    Node* node = nullptr;
    size_t atomic_idx = 0;
};

static float measure_u32(LayoutContext& ctx, const std::u32string& s, const ComputedStyle& style) {
    return measure_str(ctx, u32_to_utf8(s), style);
}

static void layout_inline_run(LayoutContext& ctx, const std::vector<InlineItem>& items, const ComputedStyle& block_style,
                              float start_x, float avail_w, float start_y, float& out_height) {
    std::vector<Run> line;
    float line_w = 0;
    float line_top = 0;
    bool pending_space = false;
    const ComputedStyle* space_style = &block_style;

    auto flush_line = [&](bool forced_empty) {
        if (line.empty()) {
            if (forced_empty) line_top += block_style.line_height;
            pending_space = false;
            return;
        }
        float baseline = 0, max_descent = 0;
        std::vector<float> asc(line.size(), 0.f);
        for (size_t i = 0; i < line.size(); ++i) {
            const Run& r = line[i];
            if (r.atomic) {
                float a = ctx.atomics[r.atomic_idx].outer_h;
                if (a > baseline) baseline = a;
                asc[i] = a;
            } else {
                const ComputedStyle* st = r.style ? r.style : &block_style;
                FontMetrics fm = ctx.text->metrics(st->font_family, st->font_size, st->font_weight, st->italic);
                float half = (st->line_height - (fm.ascent + fm.descent)) / 2.f;
                float a = half + fm.ascent;
                float d = half + fm.descent;
                if (a > baseline) baseline = a;
                if (d > max_descent) max_descent = d;
                asc[i] = a;
            }
        }
        float total = baseline + max_descent;
        if (total < 1.f) total = block_style.line_height;
        float free = avail_w - line_w;
        float offset = 0.f;
        if (block_style.text_align == TextAlign::Center) offset = std::max(0.f, free) * 0.5f;
        else if (block_style.text_align == TextAlign::Right) offset = std::max(0.f, free);
        float base_x = start_x + offset;
        for (size_t i = 0; i < line.size(); ++i) {
            const Run& r = line[i];
            if (r.atomic) {
                const Atomic& at = ctx.atomics[r.atomic_idx];
                float bx = base_x + r.x + at.ml;
                float by = start_y + line_top + baseline - at.outer_h + at.mt;
                for (const DrawCmd& c : at.cmds) {
                    DrawCmd d = c;
                    d.x += bx;
                    d.y += by;
                    ctx.cmds.push_back(std::move(d));
                }
                for (const HitBox& hb : at.hits) {
                    HitBox h = hb;
                    h.x += bx;
                    h.y += by;
                    ctx.hits.push_back(h);
                }
            } else {
                const ComputedStyle* st = r.style ? r.style : &block_style;
                DrawCmd d;
                d.kind = DrawKind::Text;
                d.text = r.text;
                d.x = base_x + r.x;
                d.y = start_y + line_top + baseline - asc[i];
                d.font_size = st->font_size;
                d.font_weight = st->font_weight;
                d.italic = st->italic;
                d.font_family = st->font_family;
                d.line_height = st->line_height;
                d.color = st->color;
                d.underline = st->underline;
                d.line_through = st->line_through;
                ctx.cmds.push_back(std::move(d));
                if (r.node && r.w > 0) {
                    ctx.hits.push_back(HitBox{r.node, base_x + r.x, start_y + line_top, r.w, total});
                }
            }
        }
        line_top += total;
        line_w = 0;
        line.clear();
        pending_space = false;
    };

    auto add_text_run = [&](const std::string& text, const ComputedStyle* st, float w, Node* node) {
        if (text.empty()) return;
        if (!line.empty() && !line.back().atomic && line.back().style == st) {
            line.back().text += text;
            float merged = measure_str(ctx, line.back().text, *st);
            line_w += merged - line.back().w;
            line.back().w = merged;
        } else {
            Run r;
            r.atomic = false;
            r.x = line_w;
            r.w = w;
            r.text = text;
            r.style = st;
            r.node = node;
            line.push_back(std::move(r));
            line_w += w;
        }
    };

    auto add_pending_space = [&]() {
        if (!pending_space) return;
        pending_space = false;
        if (line.empty()) return;
        const ComputedStyle* st = space_style ? space_style : &block_style;
        float sw = measure_str(ctx, " ", *st);
        add_text_run(" ", st, sw, nullptr);
    };

    for (const InlineItem& item : items) {
        const ComputedStyle* st = item.style ? item.style : &block_style;
        if (item.kind == InlineItem::Kind::Break) {
            flush_line(true);
            pending_space = false;
            continue;
        }
        if (item.kind == InlineItem::Kind::Atomic) {
            add_pending_space();
            const Atomic& at = ctx.atomics[item.atomic_idx];
            if (!line.empty() && line_w + at.outer_w > avail_w + 0.01f) flush_line(false);
            Run r;
            r.atomic = true;
            r.x = line_w;
            r.w = at.outer_w;
            r.atomic_idx = item.atomic_idx;
            line.push_back(r);
            line_w += at.outer_w;
            continue;
        }
        if (item.text.empty()) continue;

        std::u32string u = utf8_to_u32(item.text);
        if (st->white_space == WhiteSpace::Pre || st->white_space == WhiteSpace::PreWrap) {
            pending_space = false;
            std::string chunk;
            float chunk_w = 0;
            bool can_wrap = st->white_space == WhiteSpace::PreWrap;
            for (size_t k = 0; k < u.size(); ++k) {
                uint32_t cp = u[k];
                if (cp == '\r') {
                    if (k + 1 < u.size() && u[k + 1] == '\n') continue;
                    cp = '\n';
                }
                if (cp == '\n') {
                    if (!chunk.empty()) {
                        add_pending_space();
                        add_text_run(chunk, st, chunk_w, item.node);
                        chunk.clear();
                        chunk_w = 0;
                    }
                    flush_line(true);
                    continue;
                }
                std::string one;
                append_utf8(one, cp);
                std::string next = chunk + one;
                float w = measure_str(ctx, next, *st);
                if (can_wrap && !line.empty() && line_w + w > avail_w + 0.01f) {
                    if (!chunk.empty()) add_text_run(chunk, st, chunk_w, item.node);
                    chunk.clear();
                    flush_line(false);
                    chunk = one;
                    chunk_w = measure_str(ctx, chunk, *st);
                } else {
                    chunk = std::move(next);
                    chunk_w = w;
                }
            }
            if (!chunk.empty()) {
                add_pending_space();
                add_text_run(chunk, st, chunk_w, item.node);
            }
            continue;
        }

        // Normal / NoWrap: collapse whitespace, break at spaces, and split overlong words.
        bool can_wrap = st->white_space == WhiteSpace::Normal;
        std::u32string word;
        Node* item_node = item.node;
        auto flush_word = [&](const std::u32string& wbuf) {
            if (wbuf.empty()) return;
            std::string wtext = u32_to_utf8(wbuf);
            float ww = measure_str(ctx, wtext, *st);
            const ComputedStyle* pst = space_style ? space_style : st;
            float sw = pending_space ? measure_str(ctx, " ", *pst) : 0.f;
            bool space_before = pending_space && !line.empty();
            if (can_wrap && !line.empty() && line_w + (space_before ? sw : 0.f) + ww > avail_w + 0.01f) {
                flush_line(false);
                space_before = false;
            }
            if (space_before) {
                pending_space = false;
                add_text_run(" ", pst, sw, nullptr);
            } else {
                pending_space = false;
            }
            if (can_wrap && ww > avail_w + 0.01f && wbuf.size() > 1 && avail_w > 0.01f) {
                std::u32string chunk;
                float cw = 0;
                for (uint32_t cp : wbuf) {
                    std::u32string next = chunk;
                    next.push_back(cp);
                    float nw = measure_u32(ctx, next, *st);
                    if (!chunk.empty() && line_w + nw > avail_w + 0.01f) {
                        add_text_run(u32_to_utf8(chunk), st, cw, item_node);
                        flush_line(false);
                        chunk.clear();
                        chunk.push_back(cp);
                        cw = measure_u32(ctx, chunk, *st);
                    } else {
                        chunk = std::move(next);
                        cw = nw;
                    }
                }
                if (!chunk.empty()) add_text_run(u32_to_utf8(chunk), st, cw, item_node);
            } else {
                add_text_run(wtext, st, ww, item_node);
            }
        };
        for (uint32_t cp : u) {
            bool ws = cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == '\f';
            if (ws) {
                if (!word.empty()) {
                    flush_word(word);
                    word.clear();
                }
                pending_space = true;
                space_style = st;
            } else {
                word.push_back(cp);
            }
        }
        if (!word.empty()) flush_word(word);
    }
    flush_line(false);
    out_height = line_top;
}

// ---------------------------------------------------------------------------
// Block layout
// ---------------------------------------------------------------------------

static void push_border_rect(std::vector<DrawCmd>& out, float x, float y, float w, float h, const Color& c) {
    if (w <= 0 || h <= 0 || c.a == 0) return;
    DrawCmd d;
    d.kind = DrawKind::FillRect;
    d.x = x; d.y = y; d.w = w; d.h = h; d.color = c;
    out.push_back(d);
}

static BlockResult layout_block(LayoutContext& ctx, Node* node, const ComputedStyle& style, float outer_x, float y,
                                float avail_w, bool shrink_to_fit) {
    BlockResult res;
    float border[4], pad[4], margin[4];
    bool margin_auto[4];
    for (int i = 0; i < 4; ++i) {
        border[i] = (style.border[i].solid && style.border[i].width > 0) ? style.border[i].width : 0.f;
        pad[i] = std::max(0.f, resolve_px(style.padding[i], avail_w));
        margin_auto[i] = style.margin[i].is_auto();
        margin[i] = margin_auto[i] ? 0.f : resolve_px(style.margin[i], avail_w);
    }
    const float bl = border[3], br = border[1], bt = border[0], bb = border[2];
    const float pl = pad[3], pr = pad[1], pt = pad[0], pb = pad[2];
    float ml = margin[3], mr = margin[1], mt = margin[0], mb = margin[2];
    const bool ml_auto = margin_auto[3], mr_auto = margin_auto[1];

    ReplacedInfo ri = replaced_info(node, style);

    const float extra_w = bl + br + pl + pr;
    float content_w = 0;
    const bool auto_width = style.width.is_auto();
    if (auto_width) {
        if (shrink_to_fit) {
            float intr = intrinsic_content_width(ctx, node, style, avail_w);
            float max_content = std::max(0.f, avail_w - ml - mr - extra_w);
            content_w = std::min(intr, max_content);
        } else if (ri.is_replaced && ri.has_default_w) {
            content_w = ri.w;
        } else {
            content_w = std::max(0.f, avail_w - ml - mr - extra_w);
        }
    } else {
        float spec = resolve_px(style.width, avail_w);
        if (style.box_sizing == BoxSizing::BorderBox) content_w = std::max(0.f, spec - extra_w);
        else content_w = std::max(0.f, spec);
    }
    // min-width / max-width
    if (!style.max_width.is_auto()) {
        float v = resolve_px(style.max_width, avail_w);
        if (style.box_sizing == BoxSizing::BorderBox) v -= extra_w;
        content_w = std::min(content_w, std::max(0.f, v));
    }
    if (!style.min_width.is_auto()) {
        float v = resolve_px(style.min_width, avail_w);
        if (style.box_sizing == BoxSizing::BorderBox) v -= extra_w;
        content_w = std::max(content_w, std::max(0.f, v));
    }

    float border_box_w = content_w + extra_w;
    if (!auto_width || shrink_to_fit) {
        float remaining = avail_w - border_box_w - (ml_auto ? 0.f : ml) - (mr_auto ? 0.f : mr);
        if (remaining > 0) {
            if (ml_auto && mr_auto) { ml = mr = remaining / 2.f; }
            else if (ml_auto) ml = remaining;
            else if (mr_auto) mr = remaining;
        }
    }

    float border_x = outer_x + ml;
    float border_y = y + mt;
    float content_x = border_x + bl + pl;
    float content_y = border_y + bt + pt;

    const size_t cmd_mark = ctx.cmds.size();
    const size_t hit_mark = ctx.hits.size();
    float cursor_y = content_y;

    std::vector<InlineItem> items;
    auto flush_inline = [&]() {
        if (items.empty()) return;
        float h = 0;
        layout_inline_run(ctx, items, style, content_x, content_w, cursor_y, h);
        cursor_y += h;
        items.clear();
    };

    for (Node* child : node->children) {
        if (child->is_text()) {
            InlineItem it;
            it.kind = InlineItem::Kind::Text;
            it.text = child->data;
            it.style = &style;
            it.node = child;
            items.push_back(std::move(it));
            continue;
        }
        if (!child->is_element()) continue;
        const ComputedStyle* cs = ctx.styles.get(child);
        if (!cs || cs->display == Display::None) continue;
        if (cs->display == Display::Block || cs->display == Display::ListItem) {
            flush_inline();
            BlockResult r = layout_block(ctx, child, *cs, content_x, cursor_y, content_w, false);
            cursor_y += r.outer_height;
        } else if (cs->display == Display::InlineBlock) {
            items.push_back(make_atomic_item(ctx, child, *cs, content_w));
        } else if (child->tag == "br") {
            InlineItem it;
            it.kind = InlineItem::Kind::Break;
            items.push_back(std::move(it));
        } else {
            collect_inline(ctx, child, *cs, items, content_w);
        }
    }
    flush_inline();

    float content_h = cursor_y - content_y;
    if (!style.height.is_auto()) {
        if (style.height.kind == LengthKind::Px) {
            float h = style.height.px;
            if (style.box_sizing == BoxSizing::BorderBox) h -= (bt + bb + pt + pb);
            content_h = std::max(0.f, h);
        }
    } else if (ri.is_replaced && ri.has_default_h && node->tag != "button") {
        content_h = std::max(0.f, ri.h);
    }
    if (!style.max_height.is_auto() && style.max_height.kind == LengthKind::Px) {
        content_h = std::min(content_h, std::max(0.f, style.max_height.px));
    }
    if (!style.min_height.is_auto() && style.min_height.kind == LengthKind::Px) {
        content_h = std::max(content_h, std::max(0.f, style.min_height.px));
    }

    float border_box_h = content_h + bt + bb + pt + pb;

    // Box decoration goes before the children's commands.
    std::vector<DrawCmd> deco;
    if (style.background.a > 0) {
        DrawCmd d;
        d.kind = DrawKind::FillRect;
        d.x = border_x; d.y = border_y; d.w = border_box_w; d.h = border_box_h;
        d.color = style.background;
        d.radius = style.border_radius;
        deco.push_back(d);
    }
    if (node->is_element() && node->tag == "img" && style.background.a == 0 && border[0] + border[1] + border[2] + border[3] == 0) {
        push_border_rect(deco, border_x, border_y, border_box_w, border_box_h, Color{224, 224, 224, 255});
    }
    if (bt > 0) push_border_rect(deco, border_x, border_y, border_box_w, bt, style.border[0].color);
    if (bb > 0) push_border_rect(deco, border_x, border_y + border_box_h - bb, border_box_w, bb, style.border[2].color);
    if (bl > 0) push_border_rect(deco, border_x, border_y + bt, bl, std::max(0.f, border_box_h - bt - bb), style.border[3].color);
    if (br > 0) push_border_rect(deco, border_x + border_box_w - br, border_y + bt, br, std::max(0.f, border_box_h - bt - bb), style.border[1].color);

    ctx.cmds.insert(ctx.cmds.begin() + (ptrdiff_t)cmd_mark, deco.begin(), deco.end());

    if (style.display == Display::ListItem) {
        DrawCmd b;
        b.kind = DrawKind::Text;
        b.text = "\xE2\x80\xA2";
        b.x = content_x - style.font_size * 1.2f;
        b.font_size = style.font_size;
        b.font_weight = style.font_weight;
        b.italic = style.italic;
        b.font_family = style.font_family;
        b.line_height = style.line_height;
        b.color = style.color;
        FontMetrics fm = ctx.text->metrics(style.font_family, style.font_size, style.font_weight, style.italic);
        float half = (style.line_height - (fm.ascent + fm.descent)) / 2.f;
        b.y = content_y + std::max(0.f, half);
        ctx.cmds.insert(ctx.cmds.begin() + (ptrdiff_t)(cmd_mark + deco.size()), b);
    }

    // Simple rendering for form controls and image alt text.
    if (node->is_element() && (node->tag == "input" || node->tag == "select" || node->tag == "img")) {
        std::string label;
        if (node->tag == "input") {
            label = node->attr_or("value");
            if (label.empty()) label = node->attr_or("placeholder");
            if (label.empty() && node->attr_or("type") == "submit") label = "Submit";
        } else if (node->tag == "select") {
            for (Node* c : node->children) {
                if (c->is_element() && c->tag == "option") {
                    std::string tmp;
                    std::vector<const Node*> stack{c};
                    while (!stack.empty()) {
                        const Node* n = stack.back();
                        stack.pop_back();
                        if (n->is_text()) tmp += n->data;
                        else for (auto it = n->children.rbegin(); it != n->children.rend(); ++it) stack.push_back(*it);
                    }
                    label = trim(tmp);
                    break;
                }
            }
        } else {
            label = node->attr_or("alt");
        }
        if (!label.empty()) {
            DrawCmd d;
            d.kind = DrawKind::Text;
            d.text = label;
            d.x = content_x + (node->tag == "img" ? 4.f : 0.f);
            d.font_size = style.font_size;
            d.font_weight = style.font_weight;
            d.italic = style.italic;
            d.font_family = style.font_family;
            d.line_height = style.line_height;
            d.color = node->tag == "img" ? Color{90, 90, 90, 255} : style.color;
            FontMetrics fm = ctx.text->metrics(style.font_family, style.font_size, style.font_weight, style.italic);
            float half = (style.line_height - (fm.ascent + fm.descent)) / 2.f;
            float top = content_y + std::max(0.f, (content_h - style.line_height) / 2.f);
            if (node->tag == "img") top = content_y + 4.f;
            d.y = top + half;
            ctx.cmds.push_back(std::move(d));
        }
    }

    if (node && node->is_element() && border_box_w > 0 && border_box_h > 0) {
        HitBox hb{node, border_x, border_y, border_box_w, border_box_h};
        ctx.hits.insert(ctx.hits.begin() + (ptrdiff_t)hit_mark, hb);
    }

    res.margin_left = ml; res.margin_right = mr; res.margin_top = mt; res.margin_bottom = mb;
    res.border_x = border_x; res.border_y = border_y; res.border_w = border_box_w; res.border_h = border_box_h;
    res.content_x = content_x; res.content_y = content_y; res.content_w = content_w; res.content_h = content_h;
    res.outer_height = mt + border_box_h + mb;
    return res;
}

} // namespace

struct LayoutEngine::Impl {
    GdiText text;
};

LayoutEngine::LayoutEngine() : impl_(std::make_unique<Impl>()) {}
LayoutEngine::~LayoutEngine() = default;

float LayoutEngine::measure_text(std::string_view text, const ComputedStyle& style) {
    return impl_->text.measure(text, style.font_family, style.font_size, style.font_weight, style.italic);
}

LayoutResult LayoutEngine::layout(Document& doc, const StyleEngine& styles, float viewport_width, float viewport_height) {
    LayoutResult out;
    out.viewport_width = viewport_width;
    out.viewport_height = viewport_height;
    LayoutContext ctx{styles, &impl_->text, viewport_width, viewport_height, {}, {}, {}};

    Node* html = doc.document_element();
    Node* body = doc.body();
    const ComputedStyle* hs = html ? styles.get(html) : nullptr;
    const ComputedStyle* bs = body ? styles.get(body) : nullptr;

    Color canvas{255, 255, 255, 255};
    if (hs && hs->background.a > 0) canvas = hs->background;
    else if (bs && bs->background.a > 0) canvas = bs->background;
    out.canvas_color = canvas;

    float doc_h = viewport_height;
    if (html && hs && hs->display != Display::None) {
        BlockResult r = layout_block(ctx, html, *hs, 0.f, 0.f, viewport_width, false);
        doc_h = std::max(viewport_height, r.outer_height);
    }
    out.document_height = doc_h;
    out.commands = std::move(ctx.cmds);
    out.hit_boxes = std::move(ctx.hits);
    return out;
}

} // namespace swv
