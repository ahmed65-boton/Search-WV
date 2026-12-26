#include "html.h"

#include "util.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace swv {

namespace {

enum class TokKind { Eof, Text, StartTag, EndTag, Comment, Doctype };

struct Token {
    TokKind kind = TokKind::Eof;
    std::string name;
    std::vector<std::pair<std::string, std::string>> attrs;
    std::string data;
    bool self_closing = false;
};

bool is_rawtext_tag(std::string_view t) {
    return t == "script" || t == "style" || t == "xmp" || t == "iframe" || t == "noembed" ||
           t == "noframes" || t == "noscript" || t == "plaintext";
}
bool is_rcdata_tag(std::string_view t) { return t == "title" || t == "textarea"; }
bool is_void_tag(std::string_view t) {
    return t == "area" || t == "base" || t == "br" || t == "col" || t == "embed" || t == "hr" ||
           t == "img" || t == "input" || t == "link" || t == "meta" || t == "param" || t == "source" ||
           t == "track" || t == "wbr" || t == "basefont" || t == "bgsound" || t == "keygen";
}
bool is_head_content(std::string_view t) {
    return t == "base" || t == "basefont" || t == "bgsound" || t == "link" || t == "meta" || t == "title" ||
           t == "style" || t == "script" || t == "noscript" || t == "template" || t == "noframes";
}
bool is_block_tag(std::string_view t) {
    static const char* kBlocks[] = {
        "address", "article", "aside", "blockquote", "center", "details", "dialog", "dir", "div", "dl",
        "fieldset", "figcaption", "figure", "footer", "form", "h1", "h2", "h3", "h4", "h5", "h6",
        "header", "hgroup", "hr", "main", "menu", "nav", "ol", "p", "pre", "section", "summary", "table",
        "ul", "listing", "xmp", "plaintext",
    };
    for (const char* b : kBlocks) if (t == b) return true;
    return false;
}

class Tokenizer {
public:
    explicit Tokenizer(std::string_view html) : s_(html) {}

    Token next() {
        if (raw_mode_) return next_raw();
        Token t;
        if (i_ >= s_.size()) { t.kind = TokKind::Eof; return t; }
        if (s_[i_] == '<') return next_tag();
        // Text run up to next '<'.
        size_t start = i_;
        while (i_ < s_.size() && s_[i_] != '<') ++i_;
        t.kind = TokKind::Text;
        t.data = decode_entities(s_.substr(start, i_ - start));
        return t;
    }

private:
    static std::string decode_entities(std::string_view text) {
        std::string out;
        out.reserve(text.size());
        size_t i = 0;
        while (i < text.size()) {
            if (text[i] == '&') {
                uint32_t cp = 0;
                size_t len = 0;
                if (decode_entity_at(text, i, &cp, &len)) {
                    out += decode_numeric_entity(cp);
                    i += len;
                    continue;
                }
            }
            out.push_back(text[i++]);
        }
        return out;
    }

    Token next_raw() {
        Token t;
        // Read until case-insensitive "</raw_tag" followed by whitespace, '/', or '>'.
        size_t start = i_;
        size_t end = s_.size();
        size_t j = i_;
        while (j + 1 + raw_tag_.size() < s_.size()) {
            if (s_[j] == '<' && s_[j + 1] == '/') {
                std::string_view cand = s_.substr(j + 2, raw_tag_.size());
                if (iequals(cand, raw_tag_)) {
                    size_t after = j + 2 + raw_tag_.size();
                    if (after < s_.size() && (is_html_space(s_[after]) || s_[after] == '>' || s_[after] == '/')) {
                        end = j;
                        break;
                    }
                }
            }
            ++j;
        }
        i_ = end;
        std::string_view raw = s_.substr(start, end - start);
        if (raw.empty()) {
            // Emit the end tag for the raw element.
            raw_mode_ = false;
            t.kind = TokKind::EndTag;
            t.name = raw_tag_;
            if (i_ < s_.size()) {
                // Skip to '>'.
                size_t close = s_.find('>', i_);
                i_ = close == std::string_view::npos ? s_.size() : close + 1;
            }
            return t;
        }
        t.kind = TokKind::Text;
        if (raw_decode_) t.data = decode_entities(raw);
        else t.data = std::string(raw);
        return t;
    }

    Token next_tag() {
        Token t;
        size_t n = s_.size();
        if (i_ + 1 >= n) {
            t.kind = TokKind::Text;
            t.data = "<";
            ++i_;
            return t;
        }
        char c = s_[i_ + 1];
        if (c == '!') {
            if (i_ + 3 < n && s_[i_ + 2] == '-' && s_[i_ + 3] == '-') {
                i_ += 4;
                size_t close = s_.find("-->", i_);
                if (close == std::string_view::npos) {
                    t.data = std::string(s_.substr(i_));
                    i_ = n;
                } else {
                    t.data = std::string(s_.substr(i_, close - i_));
                    i_ = close + 3;
                }
                t.kind = TokKind::Comment;
                return t;
            }
            if (i_ + 1 < n && i_ + 8 <= n && iequals(s_.substr(i_ + 2, 7), "doctype")) {
                size_t close = s_.find('>', i_);
                size_t end = close == std::string_view::npos ? n : close;
                t.kind = TokKind::Doctype;
                t.data = trim(s_.substr(i_ + 9, end > i_ + 9 ? end - (i_ + 9) : 0));
                // Keep only the name part.
                size_t sp = t.data.find_first_of(" \t\r\n");
                if (sp != std::string::npos) t.data = t.data.substr(0, sp);
                i_ = close == std::string_view::npos ? n : close + 1;
                return t;
            }
            // Bogus comment / processing instruction.
            size_t close = s_.find('>', i_);
            size_t end = close == std::string_view::npos ? n : close;
            t.kind = TokKind::Comment;
            t.data = std::string(s_.substr(i_ + 2, end > i_ + 2 ? end - (i_ + 2) : 0));
            i_ = close == std::string_view::npos ? n : close + 1;
            return t;
        }
        if (c == '?') {
            size_t close = s_.find('>', i_);
            size_t end = close == std::string_view::npos ? n : close;
            t.kind = TokKind::Comment;
            t.data = "?" + std::string(s_.substr(i_ + 1, end > i_ + 1 ? end - (i_ + 1) : 0));
            i_ = close == std::string_view::npos ? n : close + 1;
            return t;
        }
        if (c == '/') {
            i_ += 2;
            size_t start = i_;
            while (i_ < n && (isalnum((unsigned char)s_[i_]) || s_[i_] == '-' || s_[i_] == ':' || s_[i_] == '_')) ++i_;
            t.kind = TokKind::EndTag;
            t.name = ascii_lower(s_.substr(start, i_ - start));
            size_t close = s_.find('>', i_);
            i_ = close == std::string_view::npos ? n : close + 1;
            return t;
        }
        if (!isalpha((unsigned char)c)) {
            t.kind = TokKind::Text;
            t.data = "<";
            ++i_;
            return t;
        }
        // Start tag.
        ++i_; // '<'
        size_t name_start = i_;
        while (i_ < n && !is_html_space(s_[i_]) && s_[i_] != '>' && s_[i_] != '/') ++i_;
        t.kind = TokKind::StartTag;
        t.name = ascii_lower(s_.substr(name_start, i_ - name_start));
        // Attributes.
        while (i_ < n) {
            while (i_ < n && is_html_space(s_[i_])) ++i_;
            if (i_ >= n) break;
            if (s_[i_] == '>') { ++i_; break; }
            if (s_[i_] == '/') {
                if (i_ + 1 < n && s_[i_ + 1] == '>') {
                    t.self_closing = true;
                    i_ += 2;
                    break;
                }
                ++i_;
                continue;
            }
            size_t an = i_;
            while (i_ < n && !is_html_space(s_[i_]) && s_[i_] != '=' && s_[i_] != '>' && s_[i_] != '/') ++i_;
            std::string attr_name = ascii_lower(s_.substr(an, i_ - an));
            while (i_ < n && is_html_space(s_[i_])) ++i_;
            std::string attr_val;
            if (i_ < n && s_[i_] == '=') {
                ++i_;
                while (i_ < n && is_html_space(s_[i_])) ++i_;
                if (i_ < n && (s_[i_] == '"' || s_[i_] == '\'')) {
                    char q = s_[i_++];
                    size_t vs = i_;
                    while (i_ < n && s_[i_] != q) ++i_;
                    attr_val = decode_entities(s_.substr(vs, i_ - vs));
                    if (i_ < n) ++i_;
                } else {
                    size_t vs = i_;
                    while (i_ < n && !is_html_space(s_[i_]) && s_[i_] != '>') ++i_;
                    attr_val = decode_entities(s_.substr(vs, i_ - vs));
                }
            }
            if (!attr_name.empty()) {
                bool dup = false;
                for (const auto& a : t.attrs) if (a.first == attr_name) { dup = true; break; }
                if (!dup) t.attrs.emplace_back(std::move(attr_name), std::move(attr_val));
            }
        }
        // Enter rawtext/RCDATA mode if appropriate.
        if (!t.self_closing && (is_rawtext_tag(t.name) || is_rcdata_tag(t.name))) {
            // Not for self-closing or void; RCDATA/rawtext tags never void.
            raw_mode_ = true;
            raw_tag_ = t.name;
            raw_decode_ = is_rcdata_tag(t.name);
        }
        return t;
    }

    std::string_view s_;
    size_t i_ = 0;
    bool raw_mode_ = false;
    bool raw_decode_ = false;
    std::string raw_tag_;
};

class TreeBuilder {
public:
    explicit TreeBuilder(Document& doc) : doc_(doc) {}

    void run(std::string_view html) {
        // Start from a clean document root.
        for (Node* c : doc_.root()->children) c->parent = nullptr;
        doc_.root()->children.clear();
        html_ = nullptr;
        head_ = nullptr;
        body_ = nullptr;
        stack_.clear();
        mode_ = Mode::BeforeHead;
        strip_newline_ = false;

        Tokenizer tok(html);
        for (;;) {
            Token t = tok.next();
            if (t.kind == TokKind::Eof) break;
            process(t);
        }
        finalize();
        doc_.mutations = 0;
    }

private:
    enum class Mode { BeforeHead, InHead, AfterHead, InBody, AfterBody };

    Node* current() const { return stack_.empty() ? doc_.root() : stack_.back(); }

    Node* make_element(const Token& t) {
        Node* n = doc_.create_element(t.name);
        for (const auto& a : t.attrs) n->set_attr(a.first, a.second);
        return n;
    }

    void append_text(Node* parent, const std::string& data, bool pre_newline_strip) {
        std::string d = data;
        if (d.empty()) return;
        if (!parent) parent = current();
        Node* last = parent->children.empty() ? nullptr : parent->children.back();
        if (last && last->is_text()) {
            last->data += d;
        } else {
            Node* tn = doc_.create_text(std::move(d));
            doc_.append_child(parent, tn);
        }
        (void)pre_newline_strip;
    }

    void ensure_html(const Token* t) {
        if (!html_) {
            Token tmp;
            if (t) tmp = *t;
            tmp.name = "html";
            html_ = make_element(t ? *t : tmp);
            doc_.append_child(doc_.root(), html_);
            stack_.push_back(html_);
        } else if (t) {
            for (const auto& a : t->attrs) if (!html_->has_attr(a.first)) html_->set_attr(a.first, a.second);
        }
    }

    Node* ensure_head() {
        ensure_html(nullptr);
        if (!head_) {
            // Insert head as first child of html.
            head_ = doc_.create_element("head");
            head_->parent = html_;
            html_->children.insert(html_->children.begin(), head_);
        }
        return head_;
    }

    Node* ensure_body(const Token* body_token) {
        ensure_head();
        // Pop any open head-content elements (e.g. unclosed title) and head itself.
        while (stack_.size() > 1) stack_.pop_back();
        if (!body_) {
            body_ = body_token ? make_element(*body_token) : doc_.create_element("body");
            doc_.append_child(html_, body_);
        } else if (body_token) {
            for (const auto& a : body_token->attrs) if (!body_->has_attr(a.first)) body_->set_attr(a.first, a.second);
        }
        stack_.push_back(body_);
        mode_ = Mode::InBody;
        return body_;
    }

    void close_head() {
        while (stack_.size() > 1) stack_.pop_back();
        mode_ = Mode::AfterHead;
    }

    void close_tag_in_body(const std::string& name) {
        // Find matching open element on the stack (never pop html/body implicitly except by explicit tags).
        if (name == "body" || name == "html") {
            // Leave body open, just switch mode; further content may still be appended/reprocessed.
            while (stack_.size() > 2) stack_.pop_back();
            mode_ = Mode::AfterBody;
            return;
        }
        size_t idx = (size_t)-1;
        for (size_t k = stack_.size(); k > 1; --k) {
            if (stack_[k - 1]->tag == name) { idx = k - 1; break; }
            // Don't cross table/list scope boundaries for certain tags.
            if (name == "li" && (stack_[k - 1]->tag == "ul" || stack_[k - 1]->tag == "ol")) break;
            if (name == "p" && is_block_tag(stack_[k - 1]->tag) && stack_[k - 1]->tag != "p") break;
        }
        if (idx != (size_t)-1) {
            stack_.resize(idx);
            return;
        }
        if (name == "br") {
            Token t;
            t.kind = TokKind::StartTag;
            t.name = "br";
            process(t);
            return;
        }
        if (name == "p") {
            // Implied empty <p> element.
            Node* p = doc_.create_element("p");
            doc_.append_child(current(), p);
            return;
        }
    }

    void close_open(const char* tag, std::initializer_list<const char*> stop_at) {
        for (size_t k = stack_.size(); k > 1; --k) {
            const std::string& tk = stack_[k - 1]->tag;
            if (tk == tag) {
                stack_.resize(k - 1);
                return;
            }
            for (const char* s : stop_at) if (tk == s) return;
        }
    }

    void process(const Token& t) {
        switch (t.kind) {
            case TokKind::Doctype:
                if (doc_.root()->children.empty()) {
                    Node* d = doc_.alloc(NodeType::Doctype);
                    d->data = t.data;
                    doc_.append_child(doc_.root(), d);
                }
                return;
            case TokKind::Comment: {
                Node* c = doc_.create_comment(t.data);
                Node* parent = html_ ? current() : doc_.root();
                doc_.append_child(parent, c);
                return;
            }
            case TokKind::Text:
                process_text(t.data);
                return;
            case TokKind::StartTag:
                process_start(t);
                return;
            case TokKind::EndTag:
                process_end(t);
                return;
            case TokKind::Eof:
                return;
        }
    }

    void process_text(const std::string& data_in) {
        std::string data = data_in;
        bool all_ws = true;
        for (char c : data) if (!is_html_space(c)) { all_ws = false; break; }
        // Text inside a head-content element (title/script/style) always appends to it.
        if (!body_ && stack_.size() > 1 && stack_.back() != head_ && stack_.back() != html_) {
            bool decode_strip = strip_newline_;
            if (decode_strip) {
                strip_newline_ = false;
                if (!data.empty() && data[0] == '\n') data.erase(0, 1);
                else if (!data.empty() && data[0] == '\r') {
                    data.erase(0, 1);
                    if (!data.empty() && data[0] == '\n') data.erase(0, 1);
                }
            }
            if (!data.empty()) append_text(current(), data, false);
            return;
        }
        if (mode_ == Mode::BeforeHead || mode_ == Mode::InHead || mode_ == Mode::AfterHead) {
            if (all_ws) return;
            ensure_body(nullptr);
        } else if (mode_ == Mode::AfterBody) {
            if (all_ws) return;
            // Re-enter body.
            if (stack_.empty() || stack_.back() != body_) ensure_body(nullptr);
            mode_ = Mode::InBody;
        }
        if (strip_newline_) {
            strip_newline_ = false;
            if (!data.empty() && data[0] == '\n') data.erase(0, 1);
            else if (!data.empty() && data[0] == '\r') {
                data.erase(0, 1);
                if (!data.empty() && data[0] == '\n') data.erase(0, 1);
            }
            if (data.empty()) return;
        }
        append_text(current(), data, false);
    }

    void process_start(const Token& t) {
        const std::string& name = t.name;

        if (name == "html") {
            if (html_) {
                for (const auto& a : t.attrs) if (!html_->has_attr(a.first)) html_->set_attr(a.first, a.second);
            } else {
                ensure_html(&t);
            }
            return;
        }
        if (name == "head") {
            if (!head_ && !body_) {
                ensure_html(nullptr);
                head_ = make_element(t);
                head_->parent = html_;
                html_->children.insert(html_->children.begin(), head_);
                stack_.push_back(head_);
                mode_ = Mode::InHead;
            }
            return;
        }
        if (name == "body") {
            ensure_body(&t);
            return;
        }
        // Head-content elements before body starts go into <head>.
        if (is_head_content(name) && !body_) {
            ensure_html(nullptr);
            Node* h = ensure_head();
            if (mode_ == Mode::BeforeHead || mode_ == Mode::AfterHead) {
                // Head is conceptually closed; process the element as a child of head
                // without keeping head on the stack.
                while (stack_.size() > 1) stack_.pop_back();
                Node* el = make_element(t);
                doc_.append_child(h, el);
                if (!is_void_tag(name) && !t.self_closing) stack_.push_back(el);
                if (mode_ == Mode::AfterHead) mode_ = Mode::AfterHead;
                else mode_ = Mode::InHead;
                return;
            }
            // InHead: current() is head or a head child.
            Node* el = make_element(t);
            doc_.append_child(current(), el);
            if (!is_void_tag(name) && !t.self_closing) stack_.push_back(el);
            return;
        }
        // An explicit <template>/etc. after body may be handled in body too.
        if (mode_ == Mode::BeforeHead || mode_ == Mode::InHead || mode_ == Mode::AfterHead) {
            if (mode_ == Mode::InHead || mode_ == Mode::BeforeHead || mode_ == Mode::AfterHead) {
                ensure_body(nullptr);
            }
        }
        if (mode_ == Mode::AfterBody) {
            // Reprocess in body (e.g. trailing script/style/title or other content).
            if (stack_.size() < 2 || stack_.back() != body_) ensure_body(nullptr);
            mode_ = Mode::InBody;
        }

        // In body insertion.
        if (is_void_tag(name)) {
            Node* el = make_element(t);
            doc_.append_child(current(), el);
            return;
        }
        // Implied end tags.
        if (is_block_tag(name)) {
            // Close an open <p> when a block starts (except when the block itself is p).
            if (name != "p") close_open("p", {"table", "td", "th", "button"});
        }
        if (name == "p") close_open("p", {"table", "td", "th", "button"});
        if (name == "li") close_open("li", {"ul", "ol", "menu", "dir"});
        if (name == "dd" || name == "dt") {
            for (size_t k = stack_.size(); k > 1; --k) {
                const std::string& tk = stack_[k - 1]->tag;
                if (tk == "dd" || tk == "dt") { stack_.resize(k - 1); break; }
                if (tk == "dl") break;
            }
        }
        if (name == "h1" || name == "h2" || name == "h3" || name == "h4" || name == "h5" || name == "h6") {
            const std::string& tk = current()->tag;
            if (tk.size() == 2 && tk[0] == 'h' && tk[1] >= '1' && tk[1] <= '6' && stack_.size() > 2) stack_.pop_back();
        }
        if (name == "a") close_open("a", {"table", "td", "th"});
        if (name == "button") close_open("button", {"table", "td", "th"});
        if (name == "tr") {
            close_open("tr", {"table", "tbody", "thead", "tfoot"});
        }
        if (name == "td" || name == "th") {
            close_open("td", {"tr", "table"});
            close_open("th", {"tr", "table"});
        }
        if (name == "option") close_open("option", {"select", "optgroup"});
        if (name == "optgroup") {
            close_open("option", {"select", "optgroup"});
            close_open("optgroup", {"select"});
        }
        if (name == "thead" || name == "tbody" || name == "tfoot") {
            close_open("thead", {"table"});
            close_open("tbody", {"table"});
            close_open("tfoot", {"table"});
        }
        if (name == "head") return;

        Node* el = make_element(t);
        doc_.append_child(current(), el);
        stack_.push_back(el);
        if (name == "pre" || name == "listing" || name == "textarea") strip_newline_ = true;
    }

    void process_end(const Token& t) {
        const std::string& name = t.name;
        if (name == "head") {
            if (mode_ == Mode::InHead || mode_ == Mode::BeforeHead) close_head();
            return;
        }
        if (name == "body" || name == "html") {
            if (body_ && mode_ != Mode::BeforeHead) {
                while (stack_.size() > 2) stack_.pop_back();
                mode_ = Mode::AfterBody;
            }
            return;
        }
        if (mode_ == Mode::BeforeHead || mode_ == Mode::InHead || mode_ == Mode::AfterHead) {
            // Head-content end tags: if the element is open, pop it; otherwise ignore.
            if (!stack_.empty() && stack_.size() > 1 && stack_.back()->tag == name) {
                stack_.pop_back();
            }
            return;
        }
        if (mode_ == Mode::AfterBody) {
            if (!stack_.empty() && stack_.size() > 1 && stack_.back()->tag == name) {
                stack_.pop_back();
            }
            return;
        }
        if (name == "br") {
            Token br;
            br.kind = TokKind::StartTag;
            br.name = "br";
            process(br);
            return;
        }
        close_tag_in_body(name);
    }

    void finalize() {
        ensure_html(nullptr);
        ensure_head();
        if (!body_) {
            body_ = doc_.create_element("body");
            doc_.append_child(html_, body_);
        }
        // Make sure head is first and body is the second child of html.
        auto& hc = html_->children;
        auto move_child = [&](Node* n, size_t pos) {
            auto it = std::find(hc.begin(), hc.end(), n);
            if (it == hc.end()) return;
            hc.erase(it);
            if (pos > hc.size()) pos = hc.size();
            hc.insert(hc.begin() + (ptrdiff_t)pos, n);
        };
        move_child(head_, 0);
        auto itb = std::find(hc.begin(), hc.end(), body_);
        size_t want = 1;
        if (itb != hc.end()) {
            size_t cur = (size_t)(itb - hc.begin());
            if (cur != want) move_child(body_, want);
        }
        stack_.clear();
    }

    Document& doc_;
    Node* html_ = nullptr;
    Node* head_ = nullptr;
    Node* body_ = nullptr;
    std::vector<Node*> stack_;
    Mode mode_ = Mode::BeforeHead;
    bool strip_newline_ = false;
};

} // namespace

void parse_html(Document& doc, std::string_view html) {
    TreeBuilder tb(doc);
    tb.run(html);
}

Node* import_node(Document& doc, const Node* src) {
    if (!src) return nullptr;
    switch (src->type) {
        case NodeType::Element: {
            Node* n = doc.create_element(src->tag);
            for (const auto& a : src->attrs) n->set_attr(a.first, a.second);
            for (const Node* c : src->children) {
                Node* ic = import_node(doc, c);
                if (ic) doc.append_child(n, ic);
            }
            return n;
        }
        case NodeType::Text:
            return doc.create_text(src->data);
        case NodeType::Comment:
            return doc.create_comment(src->data);
        case NodeType::Doctype: {
            Node* n = doc.alloc(NodeType::Doctype);
            n->data = src->data;
            return n;
        }
        case NodeType::Document:
            return nullptr;
    }
    return nullptr;
}

std::vector<Node*> parse_html_fragment(Document& doc, std::string_view html, std::string_view context_tag) {
    Document tmp;
    std::string wrapper = "<!DOCTYPE html><html><head></head><body></body></html>";
    parse_html(tmp, wrapper);
    Node* body = tmp.body();
    // Parse the fragment inside the context element by inserting a container of the
    // context's tag if it is not body, else directly into body.
    std::string ctx = ascii_lower(context_tag);
    Node* scope = body;
    if (ctx != "body" && ctx != "html" && !ctx.empty()) {
        // Create context element as a child of body and parse into it.
        Node* ctx_el = tmp.create_element(ctx);
        tmp.append_child(body, ctx_el);
        // Re-parse with the context element as the enclosing element: wrap in the tag.
        std::string wrapped = "<" + ctx + ">" + std::string(html) + "</" + ctx + ">";
        Document tmp2;
        parse_html(tmp2, wrapped);
        tmp2.mutations = 0;
        // Import the context element's children.
        Node* src_ctx = nullptr;
        if (tmp2.body() && !tmp2.body()->children.empty()) src_ctx = tmp2.body()->children.front();
        std::vector<Node*> out;
        if (src_ctx && src_ctx->is_element()) {
            for (const Node* c : src_ctx->children) {
                Node* n = import_node(doc, c);
                if (n) out.push_back(n);
            }
        }
        return out;
    }
    {
        Document tmp2;
        parse_html(tmp2, "<!DOCTYPE html><html><head></head><body>" + std::string(html) + "</body></html>");
        std::vector<Node*> out;
        if (tmp2.body()) {
            for (const Node* c : tmp2.body()->children) {
                Node* n = import_node(doc, c);
                if (n) out.push_back(n);
            }
        }
        return out;
    }
}

} // namespace swv
