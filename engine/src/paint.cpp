#include "paint.h"

#include "gdi_text.h"
#include "util.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace swv {

namespace {

int iround(float v) { return (int)std::lround(v); }

// Blend a possibly translucent color against white for GDI (which has no alpha).
COLORREF to_ref(const Color& c) {
    int a = c.a;
    if (a >= 255) return RGB(c.r, c.g, c.b);
    int r = (c.r * a + 255 * (255 - a)) / 255;
    int g = (c.g * a + 255 * (255 - a)) / 255;
    int b = (c.b * a + 255 * (255 - a)) / 255;
    return RGB(r, g, b);
}

HBRUSH make_brush(const Color& c) {
    return CreateSolidBrush(to_ref(c));
}

} // namespace

void Painter::paint(HDC hdc, const LayoutResult& layout, float scroll_y, int viewport_w, int viewport_h) {
    if (!hdc || viewport_w <= 0 || viewport_h <= 0) return;
    int saved = SaveDC(hdc);
    IntersectClipRect(hdc, 0, 0, viewport_w, viewport_h);

    // Canvas background.
    {
        HBRUSH bg = make_brush(layout.canvas_color);
        RECT rc{0, 0, viewport_w, viewport_h};
        FillRect(hdc, &rc, bg);
        DeleteObject(bg);
    }
    SetBkMode(hdc, TRANSPARENT);

    for (const DrawCmd& cmd : layout.commands) {
        float vy = cmd.y - scroll_y;
        if (vy > (float)viewport_h + 32.f || vy + std::max(cmd.h, cmd.line_height) < -32.f) continue;

        if (cmd.kind == DrawKind::FillRect) {
            if (cmd.color.a == 0) continue;
            int x0 = iround(cmd.x);
            int y0 = iround(vy);
            int w = iround(cmd.w);
            int h = iround(cmd.h);
            if (w <= 0 || h <= 0) continue;
            if (x0 >= viewport_w || x0 + w <= 0 || y0 >= viewport_h || y0 + h <= 0) continue;
            HBRUSH br = make_brush(cmd.color);
            if (cmd.radius > 0.5f) {
                int r = std::min(iround(cmd.radius), std::min(w, h) / 2);
                HRGN rgn = CreateRoundRectRgn(x0, y0, x0 + w + 1, y0 + h + 1, r * 2, r * 2);
                FillRgn(hdc, rgn, br);
                DeleteObject(rgn);
            } else {
                RECT r{x0, y0, x0 + w, y0 + h};
                FillRect(hdc, &r, br);
            }
            DeleteObject(br);
            continue;
        }
        if (cmd.kind == DrawKind::StrokeRoundRect) {
            if (cmd.color.a == 0) continue;
            HBRUSH br = (HBRUSH)GetStockObject(NULL_BRUSH);
            HPEN pen = CreatePen(PS_SOLID, std::max(1, iround(cmd.stroke_width)), to_ref(cmd.color));
            HGDIOBJ oldb = SelectObject(hdc, br);
            HGDIOBJ oldp = SelectObject(hdc, pen);
            RoundRect(hdc, iround(cmd.x), iround(vy), iround(cmd.x + cmd.w), iround(vy + cmd.h),
                      iround(cmd.radius * 2), iround(cmd.radius * 2));
            SelectObject(hdc, oldb);
            SelectObject(hdc, oldp);
            DeleteObject(pen);
            continue;
        }
        if (cmd.kind == DrawKind::Text) {
            if (cmd.text.empty() || cmd.color.a == 0) continue;
            if (vy > viewport_h + 64.f || vy + cmd.line_height < -64.f) continue;
            int x = iround(cmd.x);
            if (x > viewport_w) continue;
            HFONT font = text_.font_for(cmd.font_family, cmd.font_size, cmd.font_weight, cmd.italic);
            if (!font) continue;
            HGDIOBJ oldf = SelectObject(hdc, font);
            FontMetrics fm = text_.metrics(cmd.font_family, cmd.font_size, cmd.font_weight, cmd.italic);
            float half = (cmd.line_height - (fm.ascent + fm.descent)) / 2.f;
            int baseline = iround(vy + half + fm.ascent);
            std::wstring w = utf8_to_utf16(cmd.text);
            SetTextColor(hdc, to_ref(cmd.color));
            int glyph_top = iround(baseline - fm.ascent);
            TextOutW(hdc, x, glyph_top, w.data(), (int)w.size());
            if (cmd.underline || cmd.line_through) {
                float tw = text_.measure_utf16(w, cmd.font_family, cmd.font_size, cmd.font_weight, cmd.italic);
                int thickness = std::max(1, iround(cmd.font_size / 14.f));
                HBRUSH br = make_brush(cmd.color);
                if (cmd.underline) {
                    RECT r{x, baseline + thickness, x + iround(tw), baseline + 2 * thickness};
                    FillRect(hdc, &r, br);
                }
                if (cmd.line_through) {
                    int my = iround(baseline - fm.ascent * 0.32f);
                    RECT r{x, my, x + iround(tw), my + thickness};
                    FillRect(hdc, &r, br);
                }
                DeleteObject(br);
            }
            SelectObject(hdc, oldf);
            continue;
        }
    }

    RestoreDC(hdc, saved);
}

} // namespace swv
