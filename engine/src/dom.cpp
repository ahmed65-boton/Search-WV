#include "dom.h"

#include "css.h"
#include "html.h"
#include "util.h"

#include <algorithm>
#include <functional>

namespace swv {

static std::string lower_name(std::string_view s) { return ascii_lower(s); }

bool Node::has_attr(std::string_view name) const {
    for (const auto& a : attrs) if (a.first == name) return true;
    return false;
}

const std::string* Node::attr(std::string_view name) const {
    for (const auto& a : attrs) if (a.first == name) return &a.second;
    return nullptr;
}

std::string Node::attr_or(std::string_view name, std::string_view fallback) const {
    const std::string* v = attr(name);
    return v ? *v : std::string(fallback);
}

void Node::set_attr(std::string name, std::string value) {
    name = lower_name(name);
    if (name == "id" && owner) owner->invalidate_id_cache();
    for (auto& a : attrs) {
        if (a.first == name) { a.second = std::move(value); return; }
    }
    attrs.emplace_back(std::move(name), std::move(value));
}

void Node::remove_attr(std::string_view name) {
    if (name == "id" && owner) owner->invalidate_id_cache();
    for (size_t i = 0; i < attrs.size(); ++i) {
        if (attrs[i].first == name) { attrs.erase(attrs.begin() + (ptrdiff_t)i); return; }
    }
}

Node* Node::first_element_child() const {
    for (Node* c : children) if (c->is_element()) return c;
    return nullptr;
}

Node* Node::last_element_child() const {
    for (size_t i = children.size(); i > 0; --i) if (children[i - 1]->is_element()) return children[i - 1];
    return nullptr;
}

Node* Node::next_element_sibling() const {
    if (!parent) return nullptr;
    bool found = false;
    for (Node* c : parent->children) {
        if (found && c->is_element()) return c;
        if (c == this) found = true;
    }
    return nullptr;
}

Node* Node::prev_element_sibling() const {
    if (!parent) return nullptr;
    Node* prev = nullptr;
    for (Node* c : parent->children) {
        if (c == this) return prev;
        if (c->is_element()) prev = c;
    }
    return nullptr;
}

std::vector<Node*> Node::element_children() const {
    std::vector<Node*> out;
    for (Node* c : children) if (c->is_element()) out.push_back(c);
    return out;
}

Document::Document() {
    root_storage_ = std::make_unique<Node>();
    root_storage_->type = NodeType::Document;
    root_storage_->data = "#document";
    root_storage_->owner = this;
    root_ = root_storage_.get();
}

Document::~Document() = default;

void Document::invalidate_id_cache() {
    id_index_valid_ = false;
}

Node* Document::alloc(NodeType type) {
    auto n = std::make_unique<Node>();
    n->type = type;
    n->owner = this;
    Node* raw = n.get();
    nodes_.push_back(std::move(n));
    return raw;
}

Node* Document::create_element(std::string tag) {
    Node* n = alloc(NodeType::Element);
    n->tag = ascii_lower(tag);
    return n;
}

Node* Document::create_text(std::string data) {
    Node* n = alloc(NodeType::Text);
    n->data = std::move(data);
    return n;
}

Node* Document::create_comment(std::string data) {
    Node* n = alloc(NodeType::Comment);
    n->data = std::move(data);
    return n;
}

Node* Document::document_element() const {
    return root_->first_element_child();
}

Node* Document::find_first(std::string_view tag) const {
    if (!root_) return nullptr;
    std::vector<Node*> stack;
    stack.push_back(root_);
    while (!stack.empty()) {
        Node* n = stack.back();
        stack.pop_back();
        if (n->is_element() && n->tag == tag) return n;
        for (auto it = n->children.rbegin(); it != n->children.rend(); ++it) stack.push_back(*it);
    }
    return nullptr;
}

Node* Document::head() const {
    Node* html = document_element();
    if (!html) return nullptr;
    for (Node* c : html->children) {
        if (c->is_element() && c->tag == "head") return c;
    }
    return nullptr;
}

Node* Document::body() const {
    Node* html = document_element();
    if (!html) return nullptr;
    for (Node* c : html->children) {
        if (c->is_element() && (c->tag == "body" || c->tag == "frameset")) return c;
    }
    return nullptr;
}

bool Document::is_inclusive_ancestor(const Node* ancestor, const Node* node) const {
    for (const Node* n = node; n; n = n->parent) if (n == ancestor) return true;
    return false;
}

Node* Document::append_child(Node* parent, Node* child) {
    if (!parent || !child || child == parent) return child;
    if (is_inclusive_ancestor(child, parent)) return child; // prevent cycles
    for (size_t i = 0; i < parent->children.size(); ++i) {
        if (parent->children[i] == child) { parent->children.erase(parent->children.begin() + (ptrdiff_t)i); break; }
    }
    if (child->parent) remove_child(child->parent, child);
    child->parent = parent;
    parent->children.push_back(child);
    ++mutations;
    return child;
}

Node* Document::insert_before(Node* parent, Node* child, Node* reference) {
    if (!parent || !child) return child;
    if (!reference) return append_child(parent, child);
    if (reference->parent != parent) return child;
    if (child == reference) return child;
    if (is_inclusive_ancestor(child, parent)) return child;
    if (child->parent) remove_child(child->parent, child);
    auto it = std::find(parent->children.begin(), parent->children.end(), reference);
    if (it == parent->children.end()) return child;
    parent->children.insert(it, child);
    child->parent = parent;
    ++mutations;
    return child;
}

void Document::remove_child(Node* parent, Node* child) {
    if (!parent || !child || child->parent != parent) return;
    auto it = std::find(parent->children.begin(), parent->children.end(), child);
    if (it != parent->children.end()) {
        parent->children.erase(it);
        child->parent = nullptr;
        ++mutations;
    }
}

void Document::remove(Node* child) {
    if (child && child->parent) remove_child(child->parent, child);
}

Node* Document::get_element_by_id(std::string_view id) const {
    if (!id_index_valid_ || id_index_mutations_ != mutations) {
        id_index_.clear();
        std::vector<Node*> stack;
        if (root_) stack.push_back(root_);
        while (!stack.empty()) {
            Node* n = stack.back();
            stack.pop_back();
            if (n->is_element()) {
                const std::string* v = n->attr("id");
                if (v && !v->empty() && id_index_.find(*v) == id_index_.end()) id_index_.emplace(*v, n);
            }
            for (auto it = n->children.rbegin(); it != n->children.rend(); ++it) stack.push_back(*it);
        }
        id_index_mutations_ = mutations;
        id_index_valid_ = true;
    }
    if (id.empty()) return nullptr;
    auto it = id_index_.find(std::string(id));
    return it == id_index_.end() ? nullptr : it->second;
}

void Document::query_collect(const Node* node, std::string_view selectors, std::vector<Node*>& out, bool include_self) const {
    SelectorList list = parse_selector_list(selectors);
    if (list.selectors.empty()) return;
    std::vector<const Node*> stack;
    if (include_self) {
        stack.push_back(node);
    } else {
        for (auto it = node->children.rbegin(); it != node->children.rend(); ++it) stack.push_back(*it);
    }
    while (!stack.empty()) {
        const Node* n = stack.back();
        stack.pop_back();
        if (n->is_element() && selector_list_matches(n, list)) out.push_back(const_cast<Node*>(n));
        for (auto it = n->children.rbegin(); it != n->children.rend(); ++it) stack.push_back(*it);
    }
}

Node* Document::query_selector(const Node* scope, std::string_view selectors) const {
    SelectorList list = parse_selector_list(selectors);
    if (list.selectors.empty()) return nullptr;
    if (!scope) scope = root_;
    std::vector<const Node*> stack;
    for (auto it = scope->children.rbegin(); it != scope->children.rend(); ++it) stack.push_back(*it);
    while (!stack.empty()) {
        const Node* n = stack.back();
        stack.pop_back();
        if (n->is_element() && selector_list_matches(n, list)) return const_cast<Node*>(n);
        for (auto it = n->children.rbegin(); it != n->children.rend(); ++it) stack.push_back(*it);
    }
    return nullptr;
}

std::vector<Node*> Document::query_selector_all(const Node* scope, std::string_view selectors) const {
    std::vector<Node*> out;
    if (!scope) scope = root_;
    query_collect(scope, selectors, out, false);
    return out;
}

std::vector<Node*> Document::get_elements_by_tag_name(const Node* scope, std::string_view tag) const {
    std::vector<Node*> out;
    if (!scope) scope = root_;
    std::string want = lower_name(tag);
    std::vector<const Node*> stack;
    for (auto it = scope->children.rbegin(); it != scope->children.rend(); ++it) stack.push_back(*it);
    while (!stack.empty()) {
        const Node* n = stack.back();
        stack.pop_back();
        if (n->is_element() && (want == "*" || n->tag == want)) out.push_back(const_cast<Node*>(n));
        for (auto it = n->children.rbegin(); it != n->children.rend(); ++it) stack.push_back(*it);
    }
    return out;
}

std::vector<Node*> Document::get_elements_by_class_name(const Node* scope, std::string_view classes) const {
    std::vector<std::string> wanted;
    {
        size_t i = 0;
        while (i < classes.size()) {
            while (i < classes.size() && is_html_space(classes[i])) ++i;
            size_t s = i;
            while (i < classes.size() && !is_html_space(classes[i])) ++i;
            if (i > s) wanted.emplace_back(classes.substr(s, i - s));
        }
    }
    std::vector<Node*> out;
    if (wanted.empty()) return out;
    if (!scope) scope = root_;
    std::vector<std::string> patterns;
    patterns.reserve(wanted.size());
    for (const auto& w : wanted) patterns.push_back(" " + w + " ");
    std::vector<const Node*> stack;
    for (auto it = scope->children.rbegin(); it != scope->children.rend(); ++it) stack.push_back(*it);
    while (!stack.empty()) {
        const Node* n = stack.back();
        stack.pop_back();
        if (n->is_element()) {
            const std::string* cv = n->attr("class");
            if (cv) {
                std::string cls = " " + *cv + " ";
                bool all = true;
                for (const auto& pat : patterns) {
                    if (cls.find(pat) == std::string::npos) { all = false; break; }
                }
                if (all) out.push_back(const_cast<Node*>(n));
            }
        }
        for (auto it = n->children.rbegin(); it != n->children.rend(); ++it) stack.push_back(*it);
    }
    return out;
}

static bool is_void_tag(std::string_view tag) {
    return tag == "area" || tag == "base" || tag == "br" || tag == "col" || tag == "embed" ||
           tag == "hr" || tag == "img" || tag == "input" || tag == "link" || tag == "meta" ||
           tag == "param" || tag == "source" || tag == "track" || tag == "wbr";
}

void Document::serialize_node(const Node* node, std::string& out, bool parent_rawtext) const {
    switch (node->type) {
        case NodeType::Document:
            for (const Node* c : node->children) serialize_node(c, out, false);
            break;
        case NodeType::Doctype:
            out += "<!DOCTYPE ";
            out += node->data.empty() ? "html" : node->data;
            out += ">";
            break;
        case NodeType::Comment:
            out += "<!--";
            out += node->data;
            out += "-->";
            break;
        case NodeType::Text:
            if (parent_rawtext) out += node->data;
            else out += escape_html_text(node->data);
            break;
        case NodeType::Element: {
            out += "<";
            out += node->tag;
            for (const auto& [k, v] : node->attrs) {
                out += " ";
                out += k;
                out += "=\"";
                out += escape_html_attr(v);
                out += "\"";
            }
            out += ">";
            if (!is_void_tag(node->tag)) {
                bool raw = node->tag == "script" || node->tag == "style" || node->tag == "xmp" || node->tag == "textarea" || node->tag == "title";
                for (const Node* c : node->children) serialize_node(c, out, raw);
                out += "</";
                out += node->tag;
                out += ">";
            }
            break;
        }
    }
}

std::string Document::inner_html(const Node* node) const {
    std::string out;
    if (!node) return out;
    bool raw = node->is_element() && (node->tag == "script" || node->tag == "style" || node->tag == "textarea" || node->tag == "title" || node->tag == "xmp");
    for (const Node* c : node->children) serialize_node(c, out, raw);
    return out;
}

std::string Document::outer_html(const Node* node) const {
    std::string out;
    if (node) serialize_node(node, out, false);
    return out;
}

void Document::set_inner_html(Node* node, std::string_view html) {
    if (!node) return;
    for (Node* c : node->children) c->parent = nullptr;
    node->children.clear();
    std::string ctx = node->is_element() ? node->tag : std::string("body");
    std::vector<Node*> frag = parse_html_fragment(*this, html, ctx);
    for (Node* n : frag) {
        n->parent = nullptr;
        append_child(node, n);
    }
    ++mutations;
}

std::string Document::text_content(const Node* node) const {
    std::string out;
    if (!node) return out;
    std::vector<const Node*> stack;
    stack.push_back(node);
    while (!stack.empty()) {
        const Node* n = stack.back();
        stack.pop_back();
        if (n->type == NodeType::Text) { out += n->data; continue; }
        if (n->type == NodeType::Comment || n->type == NodeType::Doctype) continue;
        for (auto it = n->children.rbegin(); it != n->children.rend(); ++it) stack.push_back(*it);
    }
    return out;
}

void Document::set_text_content(Node* node, std::string_view text) {
    if (!node) return;
    for (Node* c : node->children) c->parent = nullptr;
    node->children.clear();
    if (!text.empty()) append_child(node, create_text(std::string(text)));
    ++mutations;
}

static void visit_node(Node* node, const std::function<void(Node*)>& fn) {
    fn(node);
    // Copy children because fn may mutate.
    std::vector<Node*> snapshot = node->children;
    for (Node* c : snapshot) visit_node(c, fn);
}

void Document::visit(Node* node, const std::function<void(Node*)>& fn) {
    if (!node) return;
    visit_node(node, fn);
}

} // namespace swv
