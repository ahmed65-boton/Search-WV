#include "engine.h"

#include "html.h"
#include "net.h"
#include "paint.h"
#include "util.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace swv {

std::string ascii_upper(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    }
    return out;
}

namespace {

std::string kebab_name(std::string p) {
    p = trim(p);
    if (p.rfind("--", 0) == 0) return p; // custom property
    std::string out;
    for (char c : p) {
        if (c >= 'A' && c <= 'Z') {
            if (!out.empty()) out.push_back('-');
            out.push_back((char)(c - 'A' + 'a'));
        } else {
            out.push_back(c);
        }
    }
    return ascii_lower(out);
}

std::string serialize_decls(const std::vector<Declaration>& decls) {
    std::string out;
    for (const Declaration& d : decls) {
        if (!out.empty()) out += "; ";
        out += d.name;
        out += ": ";
        out += d.value;
        if (d.important) out += " !important";
    }
    return out;
}

void set_inline_property(Node* node, const std::string& prop, const std::string& value) {
    if (!node) return;
    std::string cur = node->attr_or("style");
    std::vector<Declaration> decls = parse_declarations(cur);
    std::string name = kebab_name(prop);
    bool found = false;
    for (size_t i = 0; i < decls.size(); ++i) {
        if (decls[i].name == name) {
            if (value.empty()) {
                decls.erase(decls.begin() + (ptrdiff_t)i);
            } else {
                decls[i].value = value;
                decls[i].important = false;
            }
            found = true;
            break;
        }
    }
    if (!found && !value.empty()) {
        Declaration d;
        d.name = name;
        d.value = value;
        decls.push_back(d);
    }
    std::string text = serialize_decls(decls);
    if (text.empty()) node->remove_attr("style");
    else node->set_attr("style", text);
}

std::string get_inline_property(Node* node, const std::string& prop) {
    if (!node) return "";
    std::vector<Declaration> decls = parse_declarations(node->attr_or("style"));
    std::string name = kebab_name(prop);
    for (const Declaration& d : decls) {
        if (d.name == name) return d.value;
    }
    return "";
}

std::string length_to_css(const Length& l) {
    switch (l.kind) {
        case LengthKind::Px: {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%gpx", (double)l.px);
            return buf;
        }
        case LengthKind::Percent: {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%g%%", (double)l.pct);
            return buf;
        }
        case LengthKind::Auto: return "auto";
    }
    return "auto";
}

std::string computed_color(const Color& c) {
    char buf[64];
    if (c.a == 255) std::snprintf(buf, sizeof(buf), "rgb(%u, %u, %u)", c.r, c.g, c.b);
    else std::snprintf(buf, sizeof(buf), "rgba(%u, %u, %u, %.3f)", c.r, c.g, c.b, c.a / 255.0);
    return buf;
}

bool is_classic_script_type(const std::string& type) {
    return type.empty() || type == "text/javascript" || type == "application/javascript" ||
           type == "application/ecmascript" || type == "text/ecmascript" || type == "text/jscript";
}

bool has_token_ci(std::string_view list, std::string_view token) {
    size_t i = 0;
    while (i < list.size()) {
        while (i < list.size() && is_html_space(list[i])) ++i;
        size_t start = i;
        while (i < list.size() && !is_html_space(list[i])) ++i;
        if (i > start && iequals(list.substr(start, i - start), token)) return true;
    }
    return false;
}

std::string percent_decode_str(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            int h = hex_digit(s[i + 1]);
            int l = hex_digit(s[i + 2]);
            if (h >= 0 && l >= 0) {
                out.push_back((char)(h * 16 + l));
                i += 2;
                continue;
            }
        }
        out.push_back(s[i]);
    }
    return out;
}

std::string base64_decode(std::string_view s) {
    static const int8_t table[256] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1, -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63, 52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
        -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14, 15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40, 41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1, -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1, -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1, -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1, -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
    };
    std::string out;
    int val = 0, bits = 0;
    for (unsigned char c : s) {
        if (c == '=') break;
        int d = table[c];
        if (d < 0) continue;
        val = (val << 6) | d;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back((char)((val >> bits) & 0xFF));
        }
    }
    return out;
}

// Decode a data: URL. Returns false if it is not a data URL.
bool decode_data_url(const std::string& url, std::string* out_bytes, std::string* out_mime, std::string* out_charset) {
    if (!starts_with_ci(url, "data:")) return false;
    std::string rest = url.substr(5);
    size_t comma = rest.find(',');
    if (comma == std::string::npos) {
        *out_bytes = rest;
        *out_mime = "text/plain";
        out_charset->clear();
        return true;
    }
    std::string meta = rest.substr(0, comma);
    std::string data = rest.substr(comma + 1);
    bool base64 = false;
    std::string mime = "text/plain";
    out_charset->clear();
    {
        std::vector<std::string> parts;
        size_t start = 0;
        while (start <= meta.size()) {
            size_t semi = meta.find(';', start);
            if (semi == std::string::npos) semi = meta.size();
            parts.push_back(trim(meta.substr(start, semi - start)));
            start = semi + 1;
        }
        bool first = true;
        for (const std::string& p : parts) {
            if (p.empty()) continue;
            if (first) {
                first = false;
                mime = ascii_lower(p);
                continue;
            }
            if (iequals(p, "base64")) {
                base64 = true;
                continue;
            }
            if (starts_with_ci(p, "charset=")) {
                std::string cs = p.substr(8);
                if (cs.size() >= 2 && cs.front() == '"' && cs.back() == '"') cs = cs.substr(1, cs.size() - 2);
                *out_charset = ascii_lower(cs);
            }
        }
    }
    *out_mime = mime;
    if (base64) *out_bytes = base64_decode(data);
    else *out_bytes = percent_decode_str(data);
    return true;
}

std::string origin_of(std::string_view url) {
    size_t scheme = url.find("://");
    if (scheme == std::string_view::npos) return "";
    size_t start = scheme + 3;
    size_t end = url.find_first_of("/?#", start);
    if (end == std::string_view::npos) end = url.size();
    return ascii_lower(url.substr(0, end));
}

} // namespace

Engine::Engine() = default;
Engine::~Engine() = default;

void Engine::set_viewport(float w, float h) {
    if (w < 1.f) w = 1.f;
    if (h < 1.f) h = 1.f;
    if (w == vw_ && h == vh_) return;
    vw_ = w;
    vh_ = h;
    if (doc_) relayout_internal();
}

void Engine::relayout() {
    if (doc_) relayout_internal();
}

void Engine::relayout_internal() {
    styles_.compute(*doc_, sheets_, vw_, vh_);
    layout_ = layout_engine_.layout(*doc_, styles_, vw_, vh_);
    mutations_after_layout_ = doc_->mutations;
}

Node* Engine::node_for_id(const std::string& id) const {
    if (!doc_ || id.empty()) return nullptr;
    char* end = nullptr;
    unsigned long v = std::strtoul(id.c_str(), &end, 10);
    if (!end || *end != '\0' || v == 0) return nullptr;
    if (v == 1) return doc_->root();
    if (v >= id_to_node_.size()) return nullptr;
    return id_to_node_[v];
}

uint32_t Engine::id_for_node(const Node* node) {
    if (!node || !doc_) return 0;
    if (node == doc_->root()) return 1;
    auto it = node_to_id_.find(node);
    if (it != node_to_id_.end()) return it->second;
    uint32_t id = next_id_++;
    node_to_id_[node] = id;
    if (id_to_node_.size() <= id) id_to_node_.resize(id + 1, nullptr);
    id_to_node_[id] = const_cast<Node*>(node);
    return id;
}

bool Engine::init_js() {
    js_host_.shutdown();
    bool ok = js_host_.init([this](const std::string& method, const std::vector<std::string>& args, std::string* out) {
        return this->dispatch(method, args, out);
    });
    if (!ok) {
        logs_.push_back("[js] SpiderMonkey host failed to initialize");
        return false;
    }
    std::string err;
    if (!js_host_.eval(js_shim_source(), "swv_shim.js", &err)) {
        logs_.push_back("[js] shim error: " + err);
        js_host_.shutdown();
        return false;
    }
    return true;
}

std::string Engine::title() {
    if (!doc_) return "";
    Node* t = doc_->find_first("title");
    if (!t) return "";
    return trim(doc_->text_content(t));
}

Resource Engine::fetch_subresource(const std::string& abs) {
    auto it = prefetched_.find(abs);
    if (it != prefetched_.end()) return it->second;
    return load_resource(abs);
}

// Fetch external stylesheets and classic scripts in parallel before the
// synchronous cascade/script pass. Both the WinHTTP connection pool and the
// prefetched map make later per-resource lookups instant; execution order is
// still strictly document order.
void Engine::prefetch_subresources() {
    prefetched_.clear();
    if (!doc_) return;
    std::vector<std::string> urls;
    auto add_url = [&](const std::string& abs) {
        if (!is_http_url(abs)) return;
        for (const std::string& existing : urls) {
            if (existing == abs) return;
        }
        urls.push_back(abs);
    };
    doc_->visit(doc_->root(), [&](Node* n) {
        if (!n->is_element()) return;
        if (n->tag == "link") {
            std::string rel = n->attr_or("rel");
            if (!has_token_ci(rel, "stylesheet") || has_token_ci(rel, "alternate")) return;
            const std::string* href = n->attr("href");
            if (href && !trim(*href).empty()) add_url(resolve_url(doc_->url, *href));
        } else if (n->tag == "script") {
            std::string type = ascii_lower(trim(n->attr_or("type")));
            if (!is_classic_script_type(type)) return;
            const std::string* src = n->attr("src");
            if (src && !trim(*src).empty()) add_url(resolve_url(doc_->url, *src));
        }
    });
    if (urls.empty()) return;
    std::vector<Resource> results(urls.size());
    std::atomic<size_t> next{0};
    unsigned worker_count = (unsigned)std::min<size_t>(urls.size(), 6);
    std::vector<std::thread> workers;
    workers.reserve(worker_count);
    for (unsigned t = 0; t < worker_count; ++t) {
        workers.emplace_back([&]() {
            for (;;) {
                size_t i = next.fetch_add(1, std::memory_order_relaxed);
                if (i >= urls.size()) break;
                results[i] = load_resource(urls[i]);
            }
        });
    }
    for (std::thread& th : workers) th.join();
    for (size_t i = 0; i < urls.size(); ++i) {
        prefetched_.emplace(urls[i], std::move(results[i]));
    }
}

void Engine::collect_sheets() {
    sheets_.clear();
    if (!doc_) return;
    std::vector<Node*> order;
    doc_->visit(doc_->root(), [&](Node* n) {
        if (!n->is_element()) return;
        if (n->tag == "style" || n->tag == "link") order.push_back(n);
    });
    for (Node* n : order) {
        if (n->tag == "style") {
            std::string type = ascii_lower(trim(n->attr_or("type")));
            if (type.empty() || type == "text/css") {
                std::string css = doc_->text_content(n);
                if (!css.empty()) sheets_.push_back(std::move(css));
            }
        } else if (n->tag == "link") {
            std::string rel = n->attr_or("rel");
            if (!has_token_ci(rel, "stylesheet") || has_token_ci(rel, "alternate")) continue;
            const std::string* href = n->attr("href");
            if (!href || trim(*href).empty()) continue;
            std::string abs = resolve_url(doc_->url, *href);
            Resource res;
            std::string bytes;
            std::string charset;
            if (decode_data_url(abs, &bytes, &res.content_type, &charset)) {
                res.ok = true;
            } else {
                res = fetch_subresource(abs);
                bytes = res.bytes;
                charset = res.charset;
            }
            if (!res.ok) {
                logs_.push_back("[css] failed to load " + abs + (res.error.empty() ? "" : ": " + res.error));
                continue;
            }
            if (charset.empty()) charset = sniff_html_charset(bytes);
            if (charset.empty()) charset = "utf-8";
            std::string css = decode_to_utf8(bytes, charset);
            if (!css.empty()) sheets_.push_back(std::move(css));
        }
    }
}

bool Engine::navigate(const std::string& url) {
    std::string target = trim(url);
    if (target.empty()) target = "about:blank";
    for (int hop = 0; hop < 5; ++hop) {
        pending_navigation_.clear();
        bool ok = navigate_once(target);
        if (!pending_navigation_.empty()) {
            target = pending_navigation_;
            pending_navigation_.clear();
            continue;
        }
        return ok;
    }
    error_ = "Too many redirects";
    return false;
}

bool Engine::navigate_once(const std::string& url) {
    error_.clear();
    logs_.clear();
    prefetched_.clear();

    // Resolve a user-supplied path/relative reference to an absolute target.
    std::string target = trim(url);
    if (target.empty()) target = "about:blank";
    bool has_scheme = target.find("://") != std::string::npos || starts_with_ci(target, "file:") ||
                      starts_with_ci(target, "data:") || starts_with_ci(target, "about:");
    if (!has_scheme) {
        if (url_.size() > 0 && !starts_with_ci(url_, "about:") && (target[0] == '#' || target[0] == '?' ||
            target.rfind("./", 0) == 0 || target.rfind("../", 0) == 0)) {
            target = resolve_url(url_, target);
        } else if (target.size() >= 2 && target[1] == ':' && (target[2] == '\\' || target[2] == '/')) {
            target = path_to_file_url(target); // Windows drive path.
        } else if (target[0] != '/' && target[0] != '\\') {
            // Bare relative path: treat as a local file path first.
            target = path_to_file_url(target);
        }
    }

    std::string html;
    std::string base_url = target;
    std::string content_type = "text/html";
    std::string charset;

    std::string data_bytes, data_mime, data_charset;
    if (decode_data_url(target, &data_bytes, &data_mime, &data_charset)) {
        html = decode_to_utf8(data_bytes, data_charset.empty() ? "utf-8" : data_charset);
        content_type = data_mime;
        base_url = target;
    } else if (starts_with_ci(target, "about:blank")) {
        html = "<!DOCTYPE html><html><head></head><body></body></html>";
        base_url = "about:blank";
    } else {
        Resource res = load_resource(target);
        if (!res.ok) {
            error_ = res.error.empty() ? ("Failed to load " + target) : res.error;
            url_ = target;
            doc_ = std::make_unique<Document>();
            doc_->url = target;
            std::string page = "<!DOCTYPE html><html><head><title>Load error</title></head><body>"
                               "<h1>Load error</h1><pre>" + escape_html_text(target + "\n" + error_) + "</pre></body></html>";
            parse_html(*doc_, page);
            id_to_node_.assign(2, nullptr);
            id_to_node_[1] = doc_->root();
            node_to_id_.clear();
            node_to_id_[doc_->root()] = 1;
            next_id_ = 2;
            sheets_.clear();
            relayout_internal();
            js_host_.shutdown();
            return false;
        }
        html = decode_to_utf8(res.bytes, !res.charset.empty() ? res.charset : sniff_html_charset(res.bytes));
        if (!res.final_url.empty()) base_url = res.final_url;
        if (!res.content_type.empty()) content_type = res.content_type;
    }

    url_ = base_url;
    doc_ = std::make_unique<Document>();
    doc_->url = base_url;
    doc_->charset = "utf-8";
    doc_->content_type = content_type;
    parse_html(*doc_, html);
    doc_->mutations = 0;

    id_to_node_.assign(2, nullptr);
    id_to_node_[1] = doc_->root();
    node_to_id_.clear();
    node_to_id_[doc_->root()] = 1;
    next_id_ = 2;
    mutations_after_layout_ = 0;

    prefetch_subresources();
    collect_sheets();
    relayout_internal();

    if (init_js()) {
        run_page_scripts();
        if (pending_navigation_.empty() && js_host_.available()) {
            std::string ferr;
            js_host_.eval("if (typeof __swv_fire_window === 'function') { __swv_fire_window('DOMContentLoaded'); __swv_fire_window('load'); }",
                          "swv_events.js", &ferr);
            if (!ferr.empty()) logs_.push_back("[js error] load event: " + ferr);
            if (js_host_.available()) {
                js_host_.eval("if (typeof __swv_run_timers === 'function') __swv_run_timers();", "swv_timers.js", &ferr);
            }
        }
    }
    if (!pending_navigation_.empty()) return true;

    run_timers();
    if (!pending_navigation_.empty()) return true;

    if (doc_->mutations != mutations_after_layout_) {
        relayout_internal();
    }
    prefetched_.clear();
    return error_.empty();
}

void Engine::run_page_scripts() {
    if (!doc_) return;
    std::vector<Node*> scripts;
    doc_->visit(doc_->root(), [&](Node* n) {
        if (n->is_element() && n->tag == "script") scripts.push_back(n);
    });
    int index = 0;
    for (Node* s : scripts) {
        if (!pending_navigation_.empty()) break;
        std::string type = ascii_lower(trim(s->attr_or("type")));
        if (!is_classic_script_type(type)) continue;
        std::string code;
        std::string filename;
        const std::string* src = s->attr("src");
        if (src && !trim(*src).empty()) {
            std::string abs = resolve_url(doc_->url, *src);
            filename = abs;
            std::string bytes;
            std::string mime, cs;
            if (decode_data_url(abs, &bytes, &mime, &cs)) {
                code = decode_to_utf8(bytes, cs.empty() ? "utf-8" : cs);
            } else {
                Resource res = fetch_subresource(abs);
                if (!res.ok) {
                    logs_.push_back("[js] failed to load " + abs + (res.error.empty() ? "" : ": " + res.error));
                    continue;
                }
                std::string charset = !res.charset.empty() ? res.charset : sniff_html_charset(res.bytes);
                if (charset.empty()) charset = "utf-8";
                code = decode_to_utf8(res.bytes, charset);
            }
        } else {
            code = doc_->text_content(s);
            filename = doc_->url + "#script-" + std::to_string(index);
        }
        ++index;
        if (trim(code).empty()) continue;
        std::string err;
        if (!js_host_.eval(code, filename, &err)) {
            logs_.push_back("[js error] " + filename + ": " + err);
            if (!error_.empty()) error_ += "; ";
            error_ += "JavaScript error: " + err;
        }
        // Allow pending timers scheduled by the script to run before the next script.
        if (js_host_.available()) {
            std::string terr;
            js_host_.eval("if (typeof __swv_run_timers === 'function') __swv_run_timers();", "swv_timers.js", &terr);
        }
        if (!pending_navigation_.empty()) break;
    }
}

bool Engine::run_script(const std::string& code, const std::string& filename, std::string* error) {
    if (!js_host_.available()) {
        if (error) *error = "JavaScript host is not available";
        return false;
    }
    std::string err;
    if (!js_host_.eval(code, filename.empty() ? "repl.js" : filename, &err)) {
        if (error) *error = err;
        return false;
    }
    run_timers();
    if (doc_ && doc_->mutations != mutations_after_layout_) relayout_internal();
    return true;
}

void Engine::run_timers() {
    if (!js_host_.available()) return;
    std::string err;
    js_host_.eval("if (typeof __swv_run_timers === 'function') __swv_run_timers();", "swv_timers.js", &err);
    if (!err.empty()) logs_.push_back("[js error] timer: " + err);
    if (doc_ && doc_->mutations != mutations_after_layout_) relayout_internal();
}

Node* Engine::hit_test(float x, float y) const {
    for (auto it = layout_.hit_boxes.rbegin(); it != layout_.hit_boxes.rend(); ++it) {
        if (x >= it->x && x < it->x + it->w && y >= it->y && y < it->y + it->h) return it->node;
    }
    return nullptr;
}

bool Engine::click(float x, float y, std::string* navigate_url) {
    if (navigate_url) navigate_url->clear();
    if (!doc_) return false;
    Node* n = hit_test(x, y);
    while (n && !n->is_element()) n = n->parent;
    if (!n) return false;

    Node* anchor = nullptr;
    for (Node* p = n; p; p = p->parent) {
        if (p->is_element() && p->tag == "a" && p->attr("href")) { anchor = p; break; }
    }

    click_prevented_ = false;
    if (js_host_.available()) {
        uint32_t id = id_for_node(n);
        char code[96];
        std::snprintf(code, sizeof(code), "__swv_click_at(%u, %.2f, %.2f);", (unsigned)id, (double)x, (double)y);
        std::string err;
        js_host_.eval(code, "swv_click.js", &err);
        if (!err.empty()) logs_.push_back("[js error] click: " + err);
        run_timers();
    }
    if (doc_->mutations != mutations_after_layout_) relayout_internal();

    if (anchor && !click_prevented_) {
        std::string href = trim(anchor->attr_or("href"));
        if (!href.empty() && !starts_with_ci(href, "javascript:")) {
            if (navigate_url) {
                if (href[0] == '#') {
                    std::string base = doc_->url;
                    size_t hash = base.find('#');
                    if (hash != std::string::npos) base.resize(hash);
                    *navigate_url = base + href;
                } else {
                    *navigate_url = resolve_url(doc_->url, href);
                }
            }
            return true;
        }
    }
    return true;
}

void Engine::paint(HDC hdc, int w, int h, float scroll_y) {
    if (!hdc) return;
    if (!painter_) painter_ = std::make_unique<Painter>();
    painter_->paint(hdc, layout_, scroll_y, w, h);
}

std::string Engine::computed_property(const Node* node, const std::string& prop_in) {
    if (!node || !doc_) return "";
    const ComputedStyle* st = styles_.get(node);
    if (!st) return "";
    std::string p = kebab_name(prop_in);
    if (p == "color") return computed_color(st->color);
    if (p == "background-color" || p == "background") return st->background.a == 0 ? "rgba(0, 0, 0, 0)" : computed_color(st->background);
    if (p == "display") {
        switch (st->display) {
            case Display::Block: return "block";
            case Display::Inline: return "inline";
            case Display::InlineBlock: return "inline-block";
            case Display::ListItem: return "list-item";
            case Display::None: return "none";
        }
    }
    if (p == "font-size") { char b[32]; std::snprintf(b, sizeof(b), "%gpx", (double)st->font_size); return b; }
    if (p == "font-weight") return std::to_string(st->font_weight);
    if (p == "font-style") return st->italic ? "italic" : "normal";
    if (p == "font-family") return st->font_family;
    if (p == "line-height") { char b[32]; std::snprintf(b, sizeof(b), "%gpx", (double)st->line_height); return b; }
    if (p == "text-align") return st->text_align == TextAlign::Center ? "center" : (st->text_align == TextAlign::Right ? "right" : "left");
    if (p == "white-space") {
        switch (st->white_space) {
            case WhiteSpace::Normal: return "normal";
            case WhiteSpace::NoWrap: return "nowrap";
            case WhiteSpace::Pre: return "pre";
            case WhiteSpace::PreWrap: return "pre-wrap";
        }
    }
    if (p == "text-decoration" || p == "text-decoration-line") {
        if (st->underline && st->line_through) return "underline line-through";
        if (st->underline) return "underline";
        if (st->line_through) return "line-through";
        return "none";
    }
    if (p == "border-radius") { char b[32]; std::snprintf(b, sizeof(b), "%gpx", (double)st->border_radius); return b; }
    if (p == "width") return length_to_css(st->width);
    if (p == "height") return length_to_css(st->height);
    if (p == "min-width") return length_to_css(st->min_width);
    if (p == "max-width") return length_to_css(st->max_width);
    if (p == "min-height") return length_to_css(st->min_height);
    if (p == "max-height") return length_to_css(st->max_height);
    static const char* kMargin[4] = {"margin-top", "margin-right", "margin-bottom", "margin-left"};
    static const char* kPadding[4] = {"padding-top", "padding-right", "padding-bottom", "padding-left"};
    static const char* kBorder[4] = {"border-top", "border-right", "border-bottom", "border-left"};
    for (int i = 0; i < 4; ++i) {
        if (p == kMargin[i]) return length_to_css(st->margin[i]);
        if (p == "margin") return length_to_css(st->margin[0]);
        if (p == kPadding[i]) return length_to_css(st->padding[i]);
        if (p == "padding") return length_to_css(st->padding[0]);
        if (p == kBorder[i] || p == (std::string(kBorder[i]) + "-width")) {
            char b[32];
            std::snprintf(b, sizeof(b), "%gpx", (double)st->border[i].width);
            return b;
        }
        if (p == (std::string(kBorder[i]) + "-color")) return computed_color(st->border[i].color);
        if (p == (std::string(kBorder[i]) + "-style")) return st->border[i].solid ? "solid" : "none";
    }
    auto it = st->custom_props.find(prop_in);
    if (it != st->custom_props.end()) return it->second;
    return "";
}

bool Engine::dispatch(const std::string& method, const std::vector<std::string>& args, std::string* out) {
    out->clear();
    auto arg = [&](size_t i) -> std::string { return i < args.size() ? args[i] : std::string(); };
    if (!doc_) return false;
    Document& doc = *doc_;

    // ---- Global / document-level methods ----
    if (method == "viewportWidth") { *out = std::to_string((int)(vw_ + 0.5f)); return true; }
    if (method == "viewportHeight") { *out = std::to_string((int)(vh_ + 0.5f)); return true; }
    if (method == "url") { *out = url_; return true; }
    if (method == "navigate") {
        std::string v = trim(arg(0));
        if (!v.empty()) {
            std::string abs = url_.empty() ? v : resolve_url(url_, v);
            pending_navigation_ = abs;
        }
        return false;
    }
    if (method == "reload") {
        if (!url_.empty()) pending_navigation_ = url_;
        return false;
    }
    if (method == "title") { *out = title(); return true; }
    if (method == "setTitle") {
        Node* t = doc.find_first("title");
        if (!t) {
            Node* head = doc.head();
            if (head) {
                t = doc.create_element("title");
                doc.append_child(head, t);
            }
        }
        if (t) {
            doc.set_text_content(t, arg(0));
            ++doc.mutations;
        }
        return false;
    }
    if (method == "console") {
        std::string level = arg(0);
        logs_.push_back("[" + level + "] " + arg(1));
        return false;
    }
    if (method == "write") {
        Node* body = doc.body();
        if (body) {
            std::vector<Node*> frag = parse_html_fragment(doc, arg(0), "body");
            for (Node* n : frag) doc.append_child(body, n);
            ++doc.mutations;
        }
        return false;
    }

    // ---- Node methods (first argument is the node id) ----
    Node* node = node_for_id(arg(0));
    if (!node) return false;

    if (method == "nodeType") {
        switch (node->type) {
            case NodeType::Element: *out = "1"; break;
            case NodeType::Text: *out = "3"; break;
            case NodeType::Comment: *out = "8"; break;
            case NodeType::Document: *out = "9"; break;
            case NodeType::Doctype: *out = "10"; break;
        }
        return true;
    }
    if (method == "nodeName") {
        switch (node->type) {
            case NodeType::Element: *out = ascii_upper(node->tag); break;
            case NodeType::Text: *out = "#text"; break;
            case NodeType::Comment: *out = "#comment"; break;
            case NodeType::Document: *out = "#document"; break;
            case NodeType::Doctype: *out = "#documentType"; break;
        }
        return true;
    }
    if (method == "attr") {
        const std::string* v = node->attr(arg(1));
        if (!v) return false;
        *out = *v;
        return true;
    }
    if (method == "hasAttr") { *out = node->has_attr(arg(1)) ? "1" : ""; return true; }
    if (method == "setAttr") {
        std::string name = ascii_lower(trim(arg(1)));
        if (!name.empty()) {
            node->set_attr(name, arg(2));
            ++doc.mutations;
        }
        return false;
    }
    if (method == "removeAttr") {
        if (node->has_attr(arg(1))) {
            node->remove_attr(arg(1));
            ++doc.mutations;
        }
        return false;
    }
    if (method == "attrNames") {
        std::string s;
        for (size_t i = 0; i < node->attrs.size(); ++i) {
            if (i) s += ",";
            s += node->attrs[i].first;
        }
        *out = s;
        return true;
    }
    if (method == "text") { *out = doc.text_content(node); return true; }
    if (method == "setText") { doc.set_text_content(node, arg(1)); ++doc.mutations; return false; }
    if (method == "innerHTML") { *out = doc.inner_html(node); return true; }
    if (method == "setInnerHTML") { doc.set_inner_html(node, arg(1)); ++doc.mutations; return false; }
    if (method == "outerHTML") { *out = doc.outer_html(node); return true; }
    if (method == "setOuterHTML") {
        Node* parent = node->parent;
        if (parent) {
            std::string ctx = parent->is_element() ? parent->tag : std::string("body");
            std::vector<Node*> frag = parse_html_fragment(doc, arg(1), ctx);
            Node* ref = node;
            for (Node* n : frag) {
                doc.insert_before(parent, n, ref);
            }
            doc.remove_child(parent, node);
            ++doc.mutations;
        }
        return false;
    }
    if (method == "parent") {
        if (node == doc.root() || !node->parent) return false;
        uint32_t id = id_for_node(node->parent);
        if (!id) return false;
        *out = std::to_string(id);
        return true;
    }
    if (method == "children" || method == "childNodes") {
        bool elements_only = method == "children";
        std::string s;
        for (Node* c : node->children) {
            if (elements_only && !c->is_element()) continue;
            uint32_t id = id_for_node(c);
            if (!id) continue;
            if (!s.empty()) s += ",";
            s += std::to_string(id);
        }
        *out = s;
        return true;
    }
    if (method == "sibling" || method == "elementSibling") {
        bool elements_only = method == "elementSibling";
        bool forward = arg(1) == "1";
        Node* p = node->parent;
        if (!p) return false;
        auto find = [&](const Node* n, bool& missing) -> Node* {
            for (size_t i = 0; i < p->children.size(); ++i) {
                if (p->children[i] == n) {
                    missing = false;
                    if (forward) {
                        for (size_t j = i + 1; j < p->children.size(); ++j) {
                            if (!elements_only || p->children[j]->is_element()) return p->children[j];
                        }
                    } else {
                        for (size_t j = i; j > 0; --j) {
                            if (!elements_only || p->children[j - 1]->is_element()) return p->children[j - 1];
                        }
                    }
                    return nullptr;
                }
            }
            missing = true;
            return nullptr;
        };
        bool missing = true;
        Node* sib = find(node, missing);
        if (!sib) return false;
        *out = std::to_string(id_for_node(sib));
        return true;
    }
    if (method == "querySelector") {
        Node* scope = node == doc.root() ? doc.root() : node;
        Node* r = doc.query_selector(scope, arg(1));
        if (!r) return false;
        *out = std::to_string(id_for_node(r));
        return true;
    }
    if (method == "querySelectorAll") {
        std::vector<Node*> list = doc.query_selector_all(node, arg(1));
        std::string s;
        for (Node* n : list) {
            if (!s.empty()) s += ",";
            s += std::to_string(id_for_node(n));
        }
        *out = s;
        return true;
    }
    if (method == "getElementsByTagName") {
        std::vector<Node*> list = doc.get_elements_by_tag_name(node, arg(1));
        std::string s;
        for (Node* n : list) {
            if (!s.empty()) s += ",";
            s += std::to_string(id_for_node(n));
        }
        *out = s;
        return true;
    }
    if (method == "getElementsByClassName") {
        std::vector<Node*> list = doc.get_elements_by_class_name(node, arg(1));
        std::string s;
        for (Node* n : list) {
            if (!s.empty()) s += ",";
            s += std::to_string(id_for_node(n));
        }
        *out = s;
        return true;
    }
    if (method == "getElementsByName") {
        std::string want = arg(1);
        std::string s;
        std::vector<Node*> list;
        if (node == doc.root()) {
            list = doc.get_elements_by_tag_name(node, "*");
        } else {
            doc.visit(node, [&](Node* n) {
                if (n != node && n->is_element()) list.push_back(n);
            });
        }
        for (Node* n : list) {
            const std::string* v = n->attr("name");
            if (v && *v == want) {
                if (!s.empty()) s += ",";
                s += std::to_string(id_for_node(n));
            }
        }
        *out = s;
        return true;
    }
    if (method == "getById") {
        Node* r = doc.get_element_by_id(arg(1));
        if (!r) return false;
        *out = std::to_string(id_for_node(r));
        return true;
    }
    if (method == "appendChild") {
        Node* child = node_for_id(arg(1));
        if (!child) return false;
        doc.append_child(node, child);
        *out = std::to_string(id_for_node(child));
        return true;
    }
    if (method == "insertBefore") {
        Node* child = node_for_id(arg(1));
        Node* ref = node_for_id(arg(2));
        if (!child) return false;
        doc.insert_before(node, child, ref);
        *out = std::to_string(id_for_node(child));
        return true;
    }
    if (method == "removeChild") {
        Node* child = node_for_id(arg(1));
        if (child) doc.remove_child(node, child);
        return false;
    }
    if (method == "remove") { doc.remove(node); return false; }
    if (method == "contains") {
        Node* other = node_for_id(arg(1));
        *out = (other && doc.is_inclusive_ancestor(node, other)) ? "1" : "";
        return true;
    }
    if (method == "createElement" || method == "createTextNode" || method == "createComment") {
        Node* n = nullptr;
        if (method == "createElement") n = doc.create_element(ascii_lower(trim(arg(1))));
        else if (method == "createTextNode") n = doc.create_text(arg(1));
        else n = doc.create_comment(arg(1));
        if (!n) return false;
        *out = std::to_string(id_for_node(n));
        return true;
    }
    if (method == "classListAdd" || method == "classListRemove" || method == "classListContains") {
        std::string cls = trim(arg(1));
        if (cls.empty()) {
            if (method == "classListContains") { *out = ""; return true; }
            return false;
        }
        std::vector<std::string> tokens;
        {
            std::string cur = node->attr_or("class");
            size_t i = 0;
            while (i < cur.size()) {
                while (i < cur.size() && is_html_space(cur[i])) ++i;
                size_t start = i;
                while (i < cur.size() && !is_html_space(cur[i])) ++i;
                if (i > start) tokens.push_back(cur.substr(start, i - start));
            }
        }
        auto it = std::find(tokens.begin(), tokens.end(), cls);
        if (method == "classListContains") {
            *out = it != tokens.end() ? "1" : "";
            return true;
        }
        if (method == "classListAdd") {
            if (it == tokens.end()) {
                tokens.push_back(cls);
                std::string joined;
                for (size_t i = 0; i < tokens.size(); ++i) { if (i) joined += " "; joined += tokens[i]; }
                node->set_attr("class", joined);
                ++doc.mutations;
            }
            return false;
        }
        // classListRemove
        if (it != tokens.end()) {
            tokens.erase(it);
            std::string joined;
            for (size_t i = 0; i < tokens.size(); ++i) { if (i) joined += " "; joined += tokens[i]; }
            if (joined.empty()) node->remove_attr("class");
            else node->set_attr("class", joined);
            ++doc.mutations;
        }
        return false;
    }
    if (method == "styleSet") {
        set_inline_property(node, arg(1), trim(arg(2)));
        ++doc.mutations;
        return false;
    }
    if (method == "styleGet") {
        *out = get_inline_property(node, arg(1));
        return true;
    }
    if (method == "styleText") { *out = node->attr_or("style"); return true; }
    if (method == "styleSetAll") {
        std::string css = trim(arg(1));
        if (css.empty()) node->remove_attr("style");
        else node->set_attr("style", css);
        ++doc.mutations;
        return false;
    }
    if (method == "computedStyle") {
        // Serve fresh computed values if the script already mutated the DOM since the last layout.
        if (doc.mutations != mutations_after_layout_) relayout_internal();
        *out = computed_property(node, arg(1));
        return true;
    }
    if (method == "value") {
        if (node->tag == "textarea") { *out = doc.text_content(node); return true; }
        if (node->tag == "select") {
            Node* opt = nullptr;
            doc.visit(node, [&](Node* n) {
                if (!opt && n->tag == "option" && n->has_attr("selected")) opt = n;
            });
            if (!opt) {
                doc.visit(node, [&](Node* n) {
                    if (!opt && n->tag == "option") opt = n;
                });
            }
            *out = opt ? trim(doc.text_content(opt)) : "";
            return true;
        }
        if (node->tag == "option") { *out = node->attr_or("value", trim(doc.text_content(node))); return true; }
        *out = node->attr_or("value");
        return true;
    }
    if (method == "setValue") {
        if (node->tag == "textarea") {
            doc.set_text_content(node, arg(1));
        } else {
            node->set_attr("value", arg(1));
        }
        ++doc.mutations;
        return false;
    }
    if (method == "prop") {
        std::string name = ascii_lower(arg(1));
        if (name == "checked") *out = node->has_attr("checked") ? "1" : "";
        else if (name == "disabled") *out = node->has_attr("disabled") ? "1" : "";
        else if (name == "selected") *out = node->has_attr("selected") ? "1" : "";
        else *out = "";
        return true;
    }
    return false;
}

} // namespace swv
