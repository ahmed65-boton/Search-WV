#pragma once

#include "css.h"
#include "dom.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace swv {

enum class DrawKind { FillRect, StrokeRoundRect, Text };

// Flat display-list command in CSS pixels, relative to the document origin.
struct DrawCmd {
    DrawKind kind = DrawKind::FillRect;
    float x = 0, y = 0, w = 0, h = 0;
    Color color{0, 0, 0, 255};
    float radius = 0;        // rounded corner radius for FillRect / StrokeRoundRect
    float stroke_width = 1;  // StrokeRoundRect outline width

    // Text
    std::string text;
    std::string font_family = "sans-serif";
    float font_size = 16;
    int font_weight = 400;
    bool italic = false;
    float line_height = 19.2f;
    bool underline = false;
    bool line_through = false;
};

// Border-box hit region for a laid-out node, in document coordinates. Later
// entries are painted on top and win hit testing.
struct HitBox {
    Node* node = nullptr;
    float x = 0, y = 0, w = 0, h = 0;
};

struct LayoutResult {
    std::vector<DrawCmd> commands;
    std::vector<HitBox> hit_boxes;
    Color canvas_color{255, 255, 255, 255};
    float document_height = 0;
    float viewport_width = 0;
    float viewport_height = 0;
};

class LayoutEngine {
public:
    LayoutEngine();
    ~LayoutEngine();
    LayoutEngine(const LayoutEngine&) = delete;
    LayoutEngine& operator=(const LayoutEngine&) = delete;

    LayoutResult layout(Document& doc, const StyleEngine& styles, float viewport_width, float viewport_height);
    float measure_text(std::string_view text, const ComputedStyle& style);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace swv
