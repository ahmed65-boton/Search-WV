#include <windows.h>
#include <objbase.h>
#include <gdiplus.h>
#include <cstring>
#include "ui.h"
#include "resource.h"

using namespace Gdiplus;

struct SvgStroke {
    const float *xy;
    int count;
};

struct SvgIcon {
    const SvgStroke *strokes;
    int count;
};

#include "svg_generated.inc"

static ULONG_PTR token = 0;
static Image *logo = nullptr;
static IStream *logoStream = nullptr;

extern "C" void svg_init(void) {
    GdiplusStartupInput input;
    if (GdiplusStartup(&token, &input, nullptr) != Ok) return;

    HMODULE module = GetModuleHandleW(nullptr);
    HRSRC res = FindResourceW(module,
        MAKEINTRESOURCEW(IDR_SEARCHWV_LOGO), RT_RCDATA);

    if (!res) return;

    DWORD size = SizeofResource(module, res);
    HGLOBAL resource = LoadResource(module, res);
    const void *data = LockResource(resource);

    if (!data || !size) return;

    HGLOBAL copy = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!copy) return;

    void *ptr = GlobalLock(copy);
    if (!ptr) {
        GlobalFree(copy);
        return;
    }

    memcpy(ptr, data, size);
    GlobalUnlock(copy);

    if (SUCCEEDED(CreateStreamOnHGlobal(copy, TRUE, &logoStream))) {
        logo = Image::FromStream(logoStream);
        if (logo && logo->GetLastStatus() != Ok) {
            delete logo;
            logo = nullptr;
        }
    } else {
        GlobalFree(copy);
    }
}

extern "C" void svg_shutdown(void) {
    delete logo;
    logo = nullptr;

    if (logoStream) logoStream->Release();
    logoStream = nullptr;

    if (token) GdiplusShutdown(token);
    token = 0;
}

extern "C" BOOL svg_logo(HDC dc, int x, int y, int size) {
    RECT area={x,y,x+size,y+size};
    if(!RectVisible(dc,&area))return TRUE;
    if (!logo) return FALSE;

    Graphics g(dc);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.DrawImage(logo, Rect(x, y, size, size));

    return TRUE;
}

extern "C" void svg_draw(
    HDC dc, int icon, int x, int y, int size, COLORREF rgb
) {
    if (!token || icon < 0 ||
        icon >= (int)(sizeof(svgIcons) / sizeof(svgIcons[0]))) return;

    RECT area={x,y,x+size,y+size};
    if(!RectVisible(dc,&area))return;
    Graphics graphics(dc);
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);

    float scale = size / 24.0f;
    Pen pen(Color(255, GetRValue(rgb), GetGValue(rgb), GetBValue(rgb)),
            1.65f * scale);

    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);

    const SvgIcon &item = svgIcons[icon];

    for (int i = 0; i < item.count; ++i) {
        const SvgStroke &stroke = item.strokes[i];

        PointF points[64];

        if (stroke.count < 2 || stroke.count > 64) continue;

        for (int n = 0; n < stroke.count; ++n) {
            points[n] = PointF(
                x + stroke.xy[n * 2] * scale,
                y + stroke.xy[n * 2 + 1] * scale
            );
        }

        graphics.DrawLines(&pen, points, stroke.count);
    }
}