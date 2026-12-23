#pragma once

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

// Show a Search WV themed popup menu for a Win32 HMENU and return the
// selected command id (0 when dismissed).
UINT swv_menu_pick(HMENU menu, HWND owner, POINT point);

#ifdef __cplusplus
}
#endif
