#include <windows.h>
#include <objbase.h>
#include <gdiplus.h>
#include <cstring>
#include <vector>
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

struct IconCacheEntry {
    int icon;
    int size;
    COLORREF rgb;
    HDC dc;
    HBITMAP bitmap;
    HGDIOBJ old;
};

static std::vector<IconCacheEntry> iconCache;

static void release_icon(IconCacheEntry &entry) {
    if (entry.dc && entry.old) SelectObject(entry.dc,entry.old);
    if (entry.bitmap) DeleteObject(entry.bitmap);
    if (entry.dc) DeleteDC(entry.dc);
    entry.dc = nullptr;
    entry.bitmap = nullptr;
    entry.old = nullptr;
}

static void clear_icon_cache(void) {
    for (auto &entry : iconCache) release_icon(entry);
    iconCache.clear();
}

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
    clear_icon_cache();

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

static BOOL render_icon(IconCacheEntry &entry,int icon,int size,COLORREF rgb) {
    const SvgIcon &item = svgIcons[icon];
    float scale = size / 24.0f;

    Bitmap surface(size,size,PixelFormat32bppPARGB);
    if (surface.GetLastStatus() != Ok) return FALSE;

    Graphics g(&surface);
    if (g.GetLastStatus() != Ok) return FALSE;
    g.Clear(Color(0,0,0,0));
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);

    Pen pen(Color(255,GetRValue(rgb),GetGValue(rgb),GetBValue(rgb)),
        1.65f * scale);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);

    for (int i = 0; i < item.count; ++i) {
        const SvgStroke &stroke = item.strokes[i];
        if (stroke.count < 2 || stroke.count > 64) continue;

        PointF points[64];
        for (int n = 0; n < stroke.count; ++n) {
            points[n] = PointF(
                stroke.xy[n * 2] * scale,
                stroke.xy[n * 2 + 1] * scale
            );
        }
        g.DrawLines(&pen, points, stroke.count);
    }

    BitmapData data{};
    Rect bounds(0,0,size,size);
    if (surface.LockBits(&bounds,ImageLockModeRead,PixelFormat32bppPARGB,&data) != Ok)
        return FALSE;

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void *bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if (bitmap && bits) {
        const unsigned char *src = static_cast<const unsigned char*>(data.Scan0);
        unsigned char *dst = static_cast<unsigned char*>(bits);
        for (int y = 0; y < size; ++y) {
            const unsigned char *row = data.Stride >= 0
                ? src + y * data.Stride
                : src + (size - 1 - y) * (-data.Stride);
            memcpy(dst + (size_t)y * size * 4,row,(size_t)size * 4);
        }
    }
    surface.UnlockBits(&data);

    if (!bitmap || !bits) {
        if (bitmap) DeleteObject(bitmap);
        return FALSE;
    }

    HDC dc = CreateCompatibleDC(nullptr);
    HGDIOBJ old = dc ? SelectObject(dc,bitmap) : nullptr;
    if (!dc || !old || old == HGDI_ERROR) {
        if (dc && old && old != HGDI_ERROR) SelectObject(dc,old);
        DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        return FALSE;
    }

    entry.icon = icon;
    entry.size = size;
    entry.rgb = rgb;
    entry.dc = dc;
    entry.bitmap = bitmap;
    entry.old = old;
    return TRUE;
}

extern "C" void svg_draw(
    HDC dc, int icon, int x, int y, int size, COLORREF rgb
) {
    if (!token || icon < 0 ||
        icon >= (int)(sizeof(svgIcons) / sizeof(svgIcons[0]))) return;

    RECT area={x,y,x+size,y+size};
    if(!RectVisible(dc,&area))return;
    if (size <= 0) return;

    for (const auto &entry : iconCache) {
        if (entry.icon == icon && entry.size == size && entry.rgb == rgb) {
            BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            AlphaBlend(dc,x,y,size,size,entry.dc,0,0,size,size,blend);
            return;
        }
    }

    if (iconCache.size() >= 512) clear_icon_cache();
    IconCacheEntry entry{};
    if (!render_icon(entry,icon,size,rgb)) return;
    AlphaBlend(dc,x,y,size,size,entry.dc,0,0,size,size,
        BLENDFUNCTION{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA });
    iconCache.push_back(entry);
}
