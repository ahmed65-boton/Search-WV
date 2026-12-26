#pragma once
#include "gdi_text.h"
#include "layout.h"

#include <windows.h>

namespace swv {

class Painter {
public:
    // Paints the display list onto `hdc` (any HDC, including a memory DC for
    // double buffering). `scroll_y` is the vertical scroll offset in CSS px.
    void paint(HDC hdc, const LayoutResult& layout, float scroll_y, int viewport_w, int viewport_h);

private:
    GdiText text_;
};

} // namespace swv
