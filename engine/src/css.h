#pragma once
#include "dom.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace swv {

struct Color {
    uint8_t r = 0, g = 0, b = 0, a = 255;
    bool transparent() const { return a == 0; }
    bool operator==(const Color& o) const { return r == o.r && g == o.g && b == o.b && a == o.a; }
};

enum class LengthKind { Auto, Px, Percent };
struct Length {
    LengthKind kind = LengthKind::Auto;
    float px = 0;
    float pct = 0;
    static Length Auto() { return Length{}; }
    static Length Px(float v) { Length l; l.kind = LengthKind::Px; l.px = v; return l; }
    static Length Percent(float v) { Length l; l.kind = LengthKind::Percent; l.pct = v; return l; }
    bool is_auto() const { return kind == LengthKind::Auto; }
    bool is_zero() const { return kind == LengthKind::Px && px == 0; }
};

enum class Display { Inline, Block, InlineBlock, ListItem, None };
enum class TextAlign { Left, Center, Right };
enum class WhiteSpace { Normal, NoWrap, Pre, PreWrap };
enum class BoxSizing { ContentBox, BorderBox };

struct BorderSide {
    float width = 0;
    bool solid = false;
    Color color{0, 0, 0, 255};
};

struct ComputedStyle {
    Display display = Display::Inline;
    Color color{0, 0, 0, 255};
    Color background{0, 0, 0, 0};
    float font_size = 16.f;
    int font_weight = 400;
    bool italic = false;
    std::string font_family = "sans-serif";
    float line_height = 19.2f;
    TextAlign text_align = TextAlign::Left;
    WhiteSpace white_space = WhiteSpace::Normal;
    bool underline = false;
    bool line_through = false;
    BoxSizing box_sizing = BoxSizing::ContentBox;
    Length width, height, min_width, max_width, min_height, max_height;
    Length margin[4];   // top right bottom left
    Length padding[4];  // top right bottom left
    BorderSide border[4]; // top right bottom left
    float border_radius = 0;
    std::unordered_map<std::string, std::string> custom_props;
};

struct AtRuleContext {
    float viewport_width = 800;
    float viewport_height = 600;
};

struct Declaration {
    std::string name;
    std::string value;
    bool important = false;
};

struct SelectorList;

enum class AttrOp { Exists, Equals, Includes, DashMatch, Prefix, Suffix, Substring };

struct SimpleSelector {
    enum class Kind { Universal, Type, Id, Class, Attribute, PseudoClass, PseudoElement } kind = Kind::Universal;
    std::string name;   // tag / id / class / attribute / pseudo name (lowercase for HTML)
    std::string value;  // attribute value
    std::string arg;    // pseudo argument
    AttrOp op = AttrOp::Exists;
    bool ci = false;
    std::shared_ptr<SelectorList> sub; // :not()/:is()/:where() argument
};

struct CompoundSelector {
    std::vector<SimpleSelector> parts;
};

enum class Combinator { None, Descendant, Child, Adjacent, GeneralSibling };

struct ComplexSelector {
    std::vector<CompoundSelector> compounds;
    std::vector<Combinator> combinators; // combinators[i] joins compounds[i] and compounds[i+1]
    int spec_ids = 0;
    int spec_classes = 0;
    int spec_types = 0;
};

struct SelectorList {
    std::vector<ComplexSelector> selectors;
};

struct CssRule {
    SelectorList selectors;
    std::vector<Declaration> declarations;
    size_t order = 0;
};

SelectorList parse_selector_list(std::string_view text);
bool selector_list_matches(const Node* node, const SelectorList& list);
bool complex_selector_matches(const Node* node, const ComplexSelector& selector);
bool selector_list_valid(const SelectorList& list);
std::vector<Declaration> parse_declarations(std::string_view text);
std::vector<CssRule> parse_stylesheet(std::string_view css, size_t order_start = 0,
                                      const AtRuleContext* at = nullptr);

bool parse_color(std::string_view value, Color* out);
bool parse_length(std::string_view value, float font_size, float root_font_size,
                  float viewport_w, float viewport_h, bool allow_auto, Length* out);
std::string color_to_css(const Color& c);

class StyleEngine {
public:
    void compute(Document& doc, const std::vector<std::string>& author_sheets,
                 float viewport_width, float viewport_height);
    const ComputedStyle* get(const Node* node) const;
    const ComputedStyle& style_for(const Node* node) const;
    const std::unordered_map<const Node*, ComputedStyle>& styles() const { return styles_; }
    float root_font_size() const { return root_font_size_; }

    static const ComputedStyle& initial_style();
    static const std::vector<CssRule>& ua_rules();

private:
    void compute_children(const Node* parent_node, const ComputedStyle& parent_style,
                          const std::vector<CssRule>& rules, float vw, float vh);

    std::unordered_map<const Node*, ComputedStyle> styles_;
    float root_font_size_ = 16.f;
};

} // namespace swv
