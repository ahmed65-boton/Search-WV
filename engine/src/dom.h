#pragma once
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <cstddef>
#include <utility>
#include <vector>

namespace swv {

class Document;

enum class NodeType { Document, Element, Text, Comment, Doctype };

struct Node {
    NodeType type = NodeType::Text;
    Node* parent = nullptr;
    Document* owner = nullptr;
    std::vector<Node*> children;

    // Element
    std::string tag;   // lowercase for HTML elements
    std::vector<std::pair<std::string, std::string>> attrs;

    // Text / Comment / Doctype name
    std::string data;

    bool is_element() const { return type == NodeType::Element; }
    bool is_text() const { return type == NodeType::Text; }
    bool is_comment() const { return type == NodeType::Comment; }
    bool is_doctype() const { return type == NodeType::Doctype; }

    bool has_attr(std::string_view name) const;
    const std::string* attr(std::string_view name) const;
    std::string attr_or(std::string_view name, std::string_view fallback = {}) const;
    void set_attr(std::string name, std::string value);
    void remove_attr(std::string_view name);

    Node* first_element_child() const;
    Node* last_element_child() const;
    Node* next_element_sibling() const;
    Node* prev_element_sibling() const;
    std::vector<Node*> element_children() const;
};

class Document {
public:
    Document();
    ~Document();

    Node* root() const { return root_; }

    Node* alloc(NodeType type);
    Node* create_element(std::string tag);
    Node* create_text(std::string data);
    Node* create_comment(std::string data);

    Node* document_element() const;
    Node* head() const;
    Node* body() const;
    Node* find_first(std::string_view tag) const;

    Node* append_child(Node* parent, Node* child);
    Node* insert_before(Node* parent, Node* child, Node* reference);
    void remove_child(Node* parent, Node* child);
    void remove(Node* child);
    bool is_inclusive_ancestor(const Node* ancestor, const Node* node) const;

    Node* get_element_by_id(std::string_view id) const;
    // Called when an element's id attribute changes so the id lookup table is rebuilt.
    void invalidate_id_cache();
    Node* query_selector(const Node* scope, std::string_view selectors) const;
    std::vector<Node*> query_selector_all(const Node* scope, std::string_view selectors) const;
    std::vector<Node*> get_elements_by_tag_name(const Node* scope, std::string_view tag) const;
    std::vector<Node*> get_elements_by_class_name(const Node* scope, std::string_view classes) const;

    std::string inner_html(const Node* node) const;
    std::string outer_html(const Node* node) const;
    void set_inner_html(Node* node, std::string_view html);
    std::string text_content(const Node* node) const;
    void set_text_content(Node* node, std::string_view text);

    void visit(Node* node, const std::function<void(Node*)>& fn);

    std::string url;
    std::string charset = "utf-8";
    std::string content_type = "text/html";
    size_t mutations = 0;

private:
    void serialize_node(const Node* node, std::string& out, bool parent_rawtext) const;
    void query_collect(const Node* node, std::string_view selectors, std::vector<Node*>& out, bool include_self) const;

    std::unique_ptr<Node> root_storage_;
    Node* root_ = nullptr;
    std::vector<std::unique_ptr<Node>> nodes_;

    // Lazy id -> first element lookup table, rebuilt when the tree or an id changes.
    mutable std::unordered_map<std::string, Node*> id_index_;
    mutable size_t id_index_mutations_ = 0;
    mutable bool id_index_valid_ = false;
};

} // namespace swv
