#pragma once

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

int swvp_dialog(
    HWND owner,
    LPCWSTR message,
    LPCWSTR title,
    UINT flags
);

UINT WINAPI swvp_picker(
    HMENU menu,
    UINT flags,
    int x,
    int y,
    HWND owner,
    LPTPMPARAMS params
);

HWND WINAPI swvp_create(
    DWORD exStyle,
    LPCWSTR className,
    LPCWSTR title,
    DWORD style,
    int x,
    int y,
    int width,
    int height,
    HWND parent,
    HMENU menu,
    HINSTANCE instance,
    LPVOID parameter
);

#ifdef __cplusplus
}
#endif
