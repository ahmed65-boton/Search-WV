#pragma once
#include <windows.h>

typedef struct SwvBackBuffer {
    HDC dc;
    HBITMAP bitmap;
    HGDIOBJ old;
    int width;
    int height;
    BOOL recreated;
} SwvBackBuffer;

static inline void swv_backbuffer_free(SwvBackBuffer *b) {
    if (!b) return;
    if (b->dc && b->old) SelectObject(b->dc, b->old);
    if (b->bitmap) DeleteObject(b->bitmap);
    if (b->dc) DeleteDC(b->dc);
    b->dc = NULL;
    b->bitmap = NULL;
    b->old = NULL;
    b->width = 0;
    b->height = 0;
    b->recreated = FALSE;
}

static inline BOOL swv_backbuffer_ensure(SwvBackBuffer *b,HDC target,int width,int height) {
    if (!b) return FALSE;
    b->recreated = FALSE;
    if (width <= 0 || height <= 0) return FALSE;
    if (b->dc && b->bitmap && b->width == width && b->height == height)
        return TRUE;

    swv_backbuffer_free(b);

    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = dc ? CreateCompatibleBitmap(target,width,height) : NULL;
    HGDIOBJ old = (dc && bitmap) ? SelectObject(dc,bitmap) : NULL;
    if (!dc || !bitmap || !old) {
        if (dc && bitmap && old) SelectObject(dc,old);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        return FALSE;
    }

    b->dc = dc;
    b->bitmap = bitmap;
    b->old = old;
    b->width = width;
    b->height = height;
    b->recreated = TRUE;
    return TRUE;
}
