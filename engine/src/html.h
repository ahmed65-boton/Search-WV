#pragma once
#include "dom.h"

#include <string>
#include <string_view>
#include <vector>

namespace swv {

// Parse a complete HTML document into `doc` (replaces existing children).
void parse_html(Document& doc, std::string_view html);

// Parse an HTML fragment in the context of `context_tag` and return the imported
// nodes, already owned by `doc` (unparented; caller appends).
std::vector<Node*> parse_html_fragment(Document& doc, std::string_view html, std::string_view context_tag = "body");

// Deep-import `src` (from any document) into `doc`, returning the new node.
Node* import_node(Document& doc, const Node* src);

} // namespace swv
